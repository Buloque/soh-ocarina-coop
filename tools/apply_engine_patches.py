# Rebuilds src/zo/engine_patches from your own Ship of Harkinian 9.3.2 source plus patches/.
import os
import subprocess

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
UPSTREAM = os.path.join(ROOT, "upstream", "Shipwright-9.3.2", "soh")
OUT = os.path.join(ROOT, "src", "zo", "engine_patches")
FILES = {
    "code_800F7260.c": "src/code/code_800F7260.c",
    "customequipment.cpp": "soh/Enhancements/customequipment.cpp",
    "z_actor.c": "src/code/z_actor.c",
    "z_camera.c": "src/code/z_camera.c",
    "z_player.c": "src/overlays/actors/ovl_player_actor/z_player.c",
    "z_player_lib.c": "src/code/z_player_lib.c",
    "z_room.c": "src/code/z_room.c",
    "z_scene_otr.cpp": "soh/z_scene_otr.cpp",
}

os.makedirs(OUT, exist_ok=True)
for name, rel in FILES.items():
    with open(os.path.join(UPSTREAM, rel), "rb") as source:
        data = source.read().replace(b"\r\n", b"\n")
    with open(os.path.join(OUT, name), "wb") as target:
        target.write(data)
    patch = os.path.join(ROOT, "patches", name + ".patch")
    if os.path.exists(patch):
        subprocess.run(["git", "-c", "core.autocrlf=false", "apply", "--directory=src/zo/engine_patches", patch],
                       cwd=ROOT, check=True)
    print("ok", name)
