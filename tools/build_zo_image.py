"""Compiles ZeldaOnline, PlayerSkin, and the 5 minimal 9.3.2 engine patches,
then prelinks them against Ship of Harkinian 9.3.2 (test_env/client1/debug/soh.pdb)
into build/zo_prelink/zo_image.h.
"""
import json
import os
import re
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VMK_DLL = os.path.join(ROOT, "upstream", "vanilla-mouse-keyboard", "dll")
sys.path.insert(0, VMK_DLL)

from pdb import Pdb
from prelink import Linker, Object, Unresolved, host_identity, plain_name, write_header

SHIP_VCXPROJ = r"D:\Dev\ShipBuild-9.3.1\soh\soh.vcxproj"
HOST_EXE = os.path.join(ROOT, "test_env", "client1", "soh.exe")
HOST_PDB = os.path.join(ROOT, "test_env", "client1", "debug", "soh.pdb")
VCVARS = r"D:\Dev\VSBuildTools\VC\Auxiliary\Build\vcvars64.bat"
VMK_BASELINE = os.path.join(VMK_DLL, "baseline.json")

# keeps the builder's folders out of __FILE__ (the doubled backslash survives the response file quoting)
TRIM = "/d1trimfile:" + ROOT + "\\\\"
OUT_DIR = os.path.join(ROOT, "build", "zo_prelink")
OBJ_DIR = os.path.join(OUT_DIR, "obj")
OVERLAY_DIR = os.path.join(OUT_DIR, "include_overlay")
OUT_HEADER = os.path.join(OUT_DIR, "zo_image.h")
SHIP_SOH_DIR = r"D:\Dev\ShipSource-9.3.1\soh"

ZO_SOURCES = [
    ("src/zo/AbiSideTables.cpp", "zo/AbiSideTables.cpp.obj"),
    ("src/zo/AbstractActorController.cpp", "zo/AbstractActorController.cpp.obj"),
    ("src/zo/AbstractActorSoundHelper.cpp", "zo/AbstractActorSoundHelper.cpp.obj"),
    ("src/zo/ByteStream.cpp", "zo/ByteStream.cpp.obj"),
    ("src/zo/HorsePuppet.cpp", "zo/HorsePuppet.cpp.obj"),
    ("src/zo/ResourceDownloader.cpp", "zo/ResourceDownloader.cpp.obj"),
    ("src/zo/sox.cpp", "zo/sox.cpp.obj"),
    ("src/zo/VoicePack.cpp", "zo/VoicePack.cpp.obj"),
    ("src/zo/ZeldaOnlineBridge.cpp", "zo/ZeldaOnlineBridge.cpp.obj"),
    ("src/zo/ZeldaOnlineClient.cpp", "zo/ZeldaOnlineClient.cpp.obj"),
    ("src/zo/ZeldaOnlineClientActorHooks.cpp", "zo/ZeldaOnlineClientActorHooks.cpp.obj"),
    ("src/zo/ZeldaOnlineClientSceneTriggers.cpp", "zo/ZeldaOnlineClientSceneTriggers.cpp.obj"),
    ("src/zo/ZeldaOnlineStoryCoop.cpp", "zo/ZeldaOnlineStoryCoop.cpp.obj"),
    ("src/zo/ZNetworking.cpp", "zo/ZNetworking.cpp.obj"),
    ("src/zo/ActorControllers/PlayerPuppetController.cpp", "zo/PlayerPuppetController.cpp.obj"),
    ("src/zo/PlayerSkin/PlayerSkin.cpp", "zo/PlayerSkin.cpp.obj"),
]

PATCH_SOURCES = [
    ("src/zo/engine_patches/z_actor.c", r"src\code\z_actor.c.obj"),
    ("src/zo/engine_patches/code_800F7260.c", r"src\code\code_800F7260.c.obj"),
    ("src/zo/engine_patches/z_scene_otr.cpp", r"soh\z_scene_otr.cpp.obj"),
    ("src/zo/engine_patches/z_room.c", r"src\code\z_room.c.obj"),
    ("src/zo/engine_patches/z_player_lib.c", r"src\code\z_player_lib.c.obj"),
    ("src/zo/engine_patches/z_player.c", r"src\overlays\actors\ovl_player_actor\z_player.c.obj"),
    ("src/zo/engine_patches/z_camera.c", r"src\code\z_camera.c.obj"),
]

REPLACE_MAP = {
    r"src\code\z_actor.c.obj": [
        "Actor_UpdateAll", "Actor_Destroy", "Actor_Spawn", "Actor_SpawnAsChild", "Actor_Delete", "Flags_UnsetSwitch",
        "Attention_Update"
    ],
    r"src\code\code_800F7260.c.obj": [
        "Audio_PlaySfxGeneral"
    ],
    r"src\code\z_room.c.obj": [
        "Room_RequestNewRoom", "func_800973FC"
    ],
    r"src\code\z_player_lib.c.obj": [
        "Player_IsCustomLinkModel", "Player_SetModelsForHoldingShield", "Player_SetModels",
        "Player_DrawImpl", "Player_OverrideLimbDrawGameplayDefault",
        "Player_OverrideLimbDrawGameplayFirstPerson", "Player_DrawHookshotReticle",
        "Player_PostLimbDrawGameplay", "func_80091738", "Player_OverrideLimbDrawPause"
    ],
    r"src\overlays\actors\ovl_player_actor\z_player.c.obj": [
        "func_80835B60", "Player_Init", "Player_DrawGameplay", "func_80851A50", "func_80852648"
    ],
    r"src\code\z_camera.c.obj": [
        "Camera_Battle1"
    ],
}

BRIDGE_EXPORTS = [
    "ZO_InitBridge",
    "ZO_Connect",
    "ZO_Disconnect",
    "ZO_IsConnected",
    "ZO_MyNetworkId",
    "ZO_SetIdentity",
    "ZO_SetPartySettings",
    "ZO_SetBehaviorOptions",
    "ZO_SetSharedSave",
    "ZO_SetDebugFollowPlayer",
    "ZO_TeleportToPlayer",
    "ZO_UnstuckMe",
    "ZO_RequestSkinZip",
    "ZO_GetSavePlayerName",
    "ZO_DebugWarp",
    "ZO_CreateParty",
    "ZO_LeaveParty",
    "ZO_InvitePlayer",
    "ZO_AcceptInvite",
    "ZO_DeclineInvite",
    "ZO_GetSnapshot",
    "ZO_ApplyPackVoices",
    "ZO_SetPackSaver",
]


def compiler_environment():
    out = subprocess.run(f'cmd /c ""{VCVARS}" >nul && set"', capture_output=True, text=True, errors="replace").stdout
    return dict(line.split("=", 1) for line in out.splitlines() if "=" in line)


def find_tool(env, name):
    for d in env.get("Path", env.get("PATH", "")).split(";"):
        p = os.path.join(d, name)
        if os.path.exists(p):
            return p
    raise SystemExit("tool not found: " + name)


def project_settings(project):
    ns = {"m": "http://schemas.microsoft.com/developer/msbuild/2003"}
    for group in ET.parse(project).getroot().findall("m:ItemDefinitionGroup", ns):
        if "Release|x64" in group.get("Condition", ""):
            compile_ = group.find("m:ClCompile", ns)
            get = lambda tag: (compile_.findtext("m:" + tag, "", ns) or "")
            includes = [p for p in get("AdditionalIncludeDirectories").split(";") if p and "%(" not in p]
            defines = [p for p in get("PreprocessorDefinitions").split(";") if p and "%(" not in p]
            options = []
            words = iter(p.strip('"') for p in get("AdditionalOptions").split() if "%(" not in p)
            for word in words:
                if word == "/external:I":
                    includes.append(next(words))
                else:
                    options.append(word)
            return includes, defines, options
    raise SystemExit("Release|x64 not found in " + project)


def prepare_header_overlay():
    """Copy the few C actor headers that name a parameter `this` into an overlay with `thisx` for C++20."""
    import re
    rx = re.compile(r"(\b\w+\*\s+)this(\b)")
    overlays_root = os.path.join(SHIP_SOH_DIR, "src", "overlays")
    for dp, _, fns in os.walk(overlays_root):
        for fn in fns:
            if fn.endswith(".h"):
                src = os.path.join(dp, fn)
                txt = open(src, encoding="utf-8", errors="replace").read()
                if rx.search(txt):
                    rel = os.path.relpath(src, SHIP_SOH_DIR)
                    dst = os.path.join(OVERLAY_DIR, rel)
                    os.makedirs(os.path.dirname(dst), exist_ok=True)
                    new_txt = rx.sub(r"\1thisx\2", txt)
                    if not os.path.exists(dst) or open(dst, encoding="utf-8").read() != new_txt:
                        with open(dst, "w", encoding="utf-8", newline="\n") as f:
                            f.write(new_txt)

    # Forwarding header for #include "soh/Enhancements/PlayerSkin/PlayerSkin.h"
    ps_fwd = os.path.join(OVERLAY_DIR, "soh", "Enhancements", "PlayerSkin", "PlayerSkin.h")
    os.makedirs(os.path.dirname(ps_fwd), exist_ok=True)
    with open(ps_fwd, "w", encoding="utf-8", newline="\n") as f:
        f.write('#pragma once\n#include "PlayerSkin/PlayerSkin.h"\n')


def latest_zo_header_mtime():
    newest = 0.0
    for rel in ("src\\zo", "src\\net\\oot_server"):
        base = os.path.join(ROOT, rel)
        for dp, _, fns in os.walk(base):
            for fn in fns:
                if fn.endswith((".h", ".hpp")):
                    newest = max(newest, os.path.getmtime(os.path.join(dp, fn)))
    return newest


def compile_one(env, cl_exe, includes, defines, options, src_rel, obj_name, hdr_mtime=0.0):
    src_path = os.path.join(ROOT, src_rel.replace("/", "\\"))
    obj_path = os.path.join(OBJ_DIR, obj_name.replace("/", "_"))
    os.makedirs(os.path.dirname(obj_path), exist_ok=True)
    if os.path.exists(obj_path) and os.path.getmtime(obj_path) > max(os.path.getmtime(src_path), hdr_mtime):
        return obj_path
    lang = ["/std:c++20", "/FIzo_compat_932.h"] if src_path.endswith(".cpp") else ["/std:clatest"]
    extra_inc = [
        OVERLAY_DIR,
        os.path.join(ROOT, "src", "zo"),
        os.path.join(ROOT, "src", "net", "oot_server"),
        os.path.join(SHIP_SOH_DIR, "src", "code"),
    ]
    args = [
        "/nologo", "/c", "/O2", "/Oi", "/Gy", "/Gw", "/MT", "/GS-", "/EHsc", "/utf-8", "/bigobj", "/w",
        "/fp:precise", "/permissive-", "/Zc:preprocessor", TRIM,
        *lang, *options,
        *["/I" + i for i in (extra_inc + includes)],
        *["/D" + d for d in defines],
        "/Fo" + obj_path, src_path,
    ]
    rsp = obj_path + ".rsp"
    with open(rsp, "w", encoding="utf-8") as f:
        f.write(" ".join('"' + a.replace('"', '\\"') + '"' for a in args))
    res = subprocess.run([cl_exe, "@" + rsp], env=env, cwd=OBJ_DIR, capture_output=True, text=True, errors="replace")
    if res.returncode != 0:
        if os.path.exists(obj_path):
            os.remove(obj_path)
        raise SystemExit(f"Compile failed for {src_rel}:\n{res.stdout[-4000:]}\n{res.stderr[-2000:]}")
    print("  compiled", src_rel, flush=True)
    return obj_path


def verify_no_collisions():
    baseline = json.load(open(VMK_BASELINE, encoding="utf-8"))
    forbidden = set(baseline.get("redirects", [])) | {
        "SohMenu::AddMenuNetwork", "ConsoleVariable::Save",
        "Player_GetMovementSpeedAndYaw", "View_ApplyPerspective", "MenuDrawItem",
        "Player_UpdateCommon", "SohInputEditorWindow::DrawButtonLine",
        "Player_GetItemOnButton", "Player_Update", "KaleidoScope_DrawEquipment",
        "Interface_DrawItemIconTexture", "Interface_Draw", "ClearAssignedTunicsBoots",
    }
    for mod, fns in REPLACE_MAP.items():
        for fn in fns:
            if fn in forbidden:
                raise SystemExit(f"HOOK COLLISION DETECTED: {fn} in {mod}")


def main():
    verify_no_collisions()
    os.makedirs(OUT_DIR, exist_ok=True)
    prepare_header_overlay()
    env = compiler_environment()
    cl_exe = find_tool(env, "cl.exe")
    includes, defines, options = project_settings(SHIP_VCXPROJ)
    if os.environ.get("COOP_TEST_HARNESS"):
        defines = list(defines) + ["COOP_TEST_HARNESS"]  # test builds only, see src/zo/TestHarness.hpp

    print("Compiling ZeldaOnline + PlayerSkin + 9.3.2 engine patches...")
    hdr_mtime = latest_zo_header_mtime()
    objects = []
    bridge_obj = None
    for src_rel, mod_name in ZO_SOURCES + PATCH_SOURCES:
        obj_path = compile_one(env, cl_exe, includes, defines, options, src_rel, mod_name, hdr_mtime)
        obj = Object(obj_path, mod_name)
        objects.append(obj)
        if src_rel.endswith("ZeldaOnlineBridge.cpp"):
            bridge_obj = obj

    print("Loading PDB:", HOST_PDB)
    pdb = Pdb(HOST_PDB, HOST_EXE)

    def resolve_pdb_data(mod_obj, sym):
        try:
            d = pdb.module(mod_obj)["data"].get(sym)
            if d:
                return d[0][1]
        except Exception:
            pass
        g = pdb.globals.get(sym)
        return g if isinstance(g, int) else None

    def register_static_actor_aliases():
        up_actors = os.path.join(ROOT, "upstream", "ocarina-coop", "soh", "src", "overlays", "actors")
        alias_rx = re.compile(
            r'^(?!extern\b|static\b|typedef\b|#)[A-Za-z_][\w]*\**\s+(g[A-Za-z0-9_]+)\s*=\s*&?([A-Za-z_][A-Za-z0-9_]+)\s*;',
            re.M,
        )
        target_renames = {
            "D_80881018": "sSpikedWallFlags",
        }
        cpp_lines = [
            "#include <cstdint>",
            'extern "C" {',
            "float D_80130F28 = 87.0f / 127.0f;",
            "extern void* gBossSstFloor;",
            "void BossSst_SetFloor(void* floor) { *(void**)gBossSstFloor = floor; }",
        ]
        seen_aliases = set()
        host_idx = 0
        for dp, _, fns in os.walk(up_actors):
            for fn in fns:
                if not fn.endswith(".c"):
                    continue
                p = os.path.join(dp, fn)
                rel = os.path.relpath(p, os.path.join(ROOT, "upstream", "ocarina-coop", "soh"))
                mod_obj = rel + ".obj"
                txt = open(p, encoding="utf-8", errors="replace").read()
                for m in alias_rx.finditer(txt):
                    alias, target = m.group(1), m.group(2)
                    if alias in seen_aliases:
                        continue
                    seen_aliases.add(alias)
                    target = target_renames.get(target, target)
                    rva = resolve_pdb_data(mod_obj, target)
                    if rva is not None:
                        h = f"__zo_host_{host_idx}"
                        host_idx += 1
                        pdb.globals[h] = rva
                        cpp_lines.append(f"extern char {h}[];")
                        cpp_lines.append(f"void* {alias} = (void*){h};")
                    else:
                        fb = f"__zo_fb_{alias}"
                        cpp_lines.append(f"static uint64_t {fb}[64] = {{0}};")
                        cpp_lines.append(f"void* {alias} = (void*){fb};")

        direct_statics = [
            ("D_80880F30", r"src\overlays\actors\ovl_Bg_Haka_Trap\z_bg_haka_trap.c.obj", "sIsSpikeWallBurning", "int32_t D_80880F30 = 0;"),
            ("sCsCamera", r"src\overlays\actors\ovl_Boss_Va\z_boss_va.c.obj", "sSubCamId", "int16_t sCsCamera = 0;"),
            ("sBossGanon2Zelda", r"src\overlays\actors\ovl_Boss_Ganon2\z_boss_ganon2.c.obj", "sZelda", "void* sBossGanon2Zelda = nullptr;"),
            ("sBossGanonCape", r"src\overlays\actors\ovl_Boss_Ganon\z_boss_ganon.c.obj", "sCape", "void* sBossGanonCape = nullptr;"),
            ("sBossGanonGanondorf", r"src\overlays\actors\ovl_Boss_Ganon\z_boss_ganon.c.obj", "sGanondorf", "void* sBossGanonGanondorf = nullptr;"),
            ("sBossGanonZelda", r"src\overlays\actors\ovl_Boss_Ganon\z_boss_ganon.c.obj", "sZelda", "void* sBossGanonZelda = nullptr;"),
            ("sTwEffects", r"src\overlays\actors\ovl_Boss_Tw\z_boss_tw.c.obj", "sEffects", "uint64_t sTwEffects[256] = {0};"),
            ("sVaEffects", r"src\overlays\actors\ovl_Boss_Va\z_boss_va.c.obj", "sEffects", "uint64_t sVaEffects[256] = {0};"),
        ]
        for sym, mod_obj, target, fallback_decl in direct_statics:
            rva = resolve_pdb_data(mod_obj, target)
            if rva is not None:
                pdb.globals[sym] = rva
            else:
                cpp_lines.append(fallback_decl)

        cpp_lines.append("}")
        alias_cpp = os.path.join(OUT_DIR, "zo_static_aliases.cpp")
        alias_obj = os.path.join(OBJ_DIR, "zo_static_aliases.cpp.obj")
        new_txt = "\n".join(cpp_lines) + "\n"
        old_txt = open(alias_cpp, encoding="utf-8").read() if os.path.exists(alias_cpp) else ""
        if new_txt != old_txt or not os.path.exists(alias_obj):
            with open(alias_cpp, "w", encoding="utf-8", newline="\n") as f:
                f.write(new_txt)
            res = subprocess.run(
                [cl_exe, "/nologo", "/c", "/O2", "/MT", "/GS-", "/std:c++20", "/Fo" + alias_obj, alias_cpp],
                env=env, cwd=OBJ_DIR, capture_output=True, text=True, errors="replace",
            )
            if res.returncode != 0:
                raise SystemExit(f"Compile failed for zo_static_aliases.cpp:\n{res.stdout}\n{res.stderr}")
        objects.append(Object(alias_obj, "zo/zo_static_aliases.cpp.obj"))

    register_static_actor_aliases()

    # Index 9.3.2 sources so any function/global inlined away by /GL in soh.exe can be compiled on demand.
    ship_root = r"D:\Dev\ShipSource-9.3.1"
    ship_build = r"D:\Dev\ShipBuild-9.3.1"
    built = set()
    ns = "{http://schemas.microsoft.com/developer/msbuild/2003}"
    for vcx in (r"soh\soh.vcxproj", r"libultraship\src\libultraship.vcxproj"):
        for item in ET.parse(os.path.join(ship_build, vcx)).getroot().iter(ns + "ClCompile"):
            if item.get("Include") and not any("true" == (c.text or "") for c in item.findall(ns + "ExcludedFromBuild")):
                built.add(os.path.normcase(os.path.normpath(item.get("Include"))))

    texts = {}
    for part in (r"soh\src", r"soh\soh", r"libultraship\src"):
        for dp, _, fns in os.walk(os.path.join(ship_root, part)):
            if "dev-bridge" in dp or "ZeldaOnline" in dp:
                continue
            for fn in fns:
                p = os.path.join(dp, fn)
                if fn.endswith((".c", ".cpp")) and os.path.normcase(os.path.normpath(p)) in built:
                    texts[os.path.relpath(p, ship_root)] = open(p, encoding="utf-8", errors="replace").read()

    def ship_module_of(rel_src):
        if rel_src.startswith("libultraship\\src\\"):
            return "libultraship.dir\\" + rel_src[len("libultraship\\src\\"):] + ".obj"
        return rel_src[len("soh\\"):] + ".obj"

    def find_defs(names):
        found = {}
        for name in names:
            plain = plain_name(name)
            parts = plain.split("::")
            short = re.escape(parts[-1])
            pats = [
                r'^(?:extern "C" )?(?!extern|static|return|else)(?:[\w:<>,\*&]+[ \t\*&]+)+' + short + r"\s*\([^;{]*\)\s*(?:const\s*)?\{",
                r'^(?:extern "C" )?(?!extern|static|typedef|#)[A-Za-z_][\w \*]*[ \*]' + short + r"\s*(?:\[[^\]\r\n]*\])*\s*(?:=|;)",
            ]
            if len(parts) > 1:
                pats.insert(0, r"^(?!\s)[^\r\n;=(]*\b" + re.escape(parts[-2] + "::" + parts[-1]) + r"\s*\([^;{]*\)\s*(?:const\s*)?[:{]")
            for pat in pats:
                rx = re.compile(pat, re.M)
                hits = [rel for rel, t in texts.items() if rx.search(t)]
                if hits:
                    found[name] = hits[0]
                    break
        return found

    # Map already-patched engine files so we don't compile the unpatched 9.3.2 copies over them!
    already_compiled = {r"soh\src\code\z_actor.c", r"soh\src\code\code_800F7260.c", r"soh\soh\z_scene_otr.cpp",
                        r"soh\src\code\z_room.c", r"soh\src\code\z_player_lib.c",
                        r"soh\src\overlays\actors\ovl_player_actor\z_player.c",
                        r"soh\src\code\z_camera.c"}
    extra_sources = set()

    roots = [("zo/ZeldaOnlineBridge.cpp.obj", fn) for fn in BRIDGE_EXPORTS]
    while True:
        linker = Linker(pdb, objects, REPLACE_MAP, hooks=[], roots=roots)
        try:
            result = linker.build()
            break
        except Unresolved as err:
            defs = find_defs(err.names)
            more = sorted(set(defs.values()) - already_compiled - extra_sources)
            print(f"Unresolved: {len(err.names)} -> pulling {len(more)} defining sources...")
            if not more:
                print(f"STILL UNRESOLVED ({len(err.names)}):")
                for n in sorted(err.names)[:60]:
                    print(" ", n, "->", plain_name(n))
                return 1
            for rel_src in more:
                extra_sources.add(rel_src)
                mod = ship_module_of(rel_src)
                src_abs = os.path.join(ship_root, rel_src)
                obj_path = os.path.join(OBJ_DIR, mod.replace("\\", "_"))
                if not (os.path.exists(obj_path) and os.path.getmtime(obj_path) > os.path.getmtime(src_abs)):
                    lang = ["/std:c++20"] if src_abs.endswith(".cpp") else ["/std:clatest"]
                    args = [
                        "/nologo", "/c", "/O2", "/Oi", "/Gy", "/Gw", "/MT", "/GS-", "/EHsc", "/utf-8", "/bigobj", "/w",
                        "/fp:precise", "/permissive-", "/Zc:preprocessor", TRIM,
                        *lang, *options,
                        *["/I" + i for i in includes],
                        *["/D" + d for d in defines],
                        "/Fo" + obj_path, src_abs,
                    ]
                    rsp = obj_path + ".rsp"
                    with open(rsp, "w", encoding="utf-8") as f:
                        f.write(" ".join('"' + a.replace('"', '\\"') + '"' for a in args))
                    res = subprocess.run([cl_exe, "@" + rsp], env=env, cwd=OBJ_DIR, capture_output=True, text=True, errors="replace")
                    if res.returncode != 0:
                        if os.path.exists(obj_path):
                            os.remove(obj_path)
                        raise SystemExit(f"Compile failed for extra {rel_src}:\n{res.stdout[-3000:]}")
                    print("  compiled (extra)", rel_src, flush=True)
                objects.append(Object(obj_path, mod))

    write_header(result, OUT_HEADER, *host_identity(HOST_EXE))
    with open(OUT_HEADER, "a", encoding="utf-8", newline="\n") as out:
        out.write("\n// Bridge entrypoints inside kImage\n")
        for fn in BRIDGE_EXPORTS:
            sym = next(s for s in bridge_obj.symbols if s and s["name"] == fn)
            out.write(f"static const unsigned kOff_{fn} = {linker.offset_of(bridge_obj, sym)}u;\n")

    print(
        f"Prelink SUCCESS: redirects={len(result['redirects'])} "
        f"missing_host={len(linker.missing_host)} "
        f"initializers={len(linker.initializers)} "
        f"image={len(result['image'])} bytes -> {OUT_HEADER}"
    )
    if linker.missing_host:
        print("Warning missing_host:", [(m, plain_name(n)) for m, n in linker.missing_host])
    return 0


if __name__ == "__main__":
    sys.exit(main())
