"""PROTOTYPE: converts a ModLoader64 "PlayAs" adult Link .zobj into a SoH skin .o2r (XML display lists).

    python tools/zobj_to_o2r.py <model.zobj> <out.o2r> <SkinName>

Covers the body (21 limbs) and the closed fists. Not covered: hands holding items (stay vanilla), gauntlets,
first person arms, blinking and mouth changes (the face is fixed on the first eye/mouth texture), child Link.
"""
import struct
import sys
import zipfile

ADULT = "objects/object_link_boy/"
# vanilla display lists replaced by a manifest piece (without items in the hand)
PIECES = {
    "Fist.L": ["gLinkAdultLeftHandClosedNearDL", "gLinkAdultLeftHandClosedFarDL"],
    "Fist.R": ["gLinkAdultRightHandClosedNearDL", "gLinkAdultRightHandClosedFarDL"],
}
CC_A = ["G_CCMUX_COMBINED", "G_CCMUX_TEXEL0", "G_CCMUX_TEXEL1", "G_CCMUX_PRIMITIVE", "G_CCMUX_SHADE",
        "G_CCMUX_ENVIRONMENT"]
CC_C = CC_A + ["G_CCMUX_SCALE", "G_CCMUX_COMBINED_ALPHA", "G_CCMUX_TEXEL0_ALPHA", "G_CCMUX_TEXEL1_ALPHA",
               "G_CCMUX_PRIMITIVE_ALPHA", "G_CCMUX_SHADE_ALPHA", "G_CCMUX_ENV_ALPHA", "G_CCMUX_LOD_FRACTION",
               "G_CCMUX_PRIM_LOD_FRAC", "G_CCMUX_K5"]
AC = ["G_ACMUX_COMBINED", "G_ACMUX_TEXEL0", "G_ACMUX_TEXEL1", "G_ACMUX_PRIMITIVE", "G_ACMUX_SHADE",
      "G_ACMUX_ENVIRONMENT"]
FMT = ["G_IM_FMT_RGBA", "G_IM_FMT_YUV", "G_IM_FMT_CI", "G_IM_FMT_IA", "G_IM_FMT_I"]
SIZ = ["G_IM_SIZ_4b", "G_IM_SIZ_8b", "G_IM_SIZ_16b", "G_IM_SIZ_32b"]
GEOMETRY = {"G_ZBUFFER": 0x1, "G_SHADE": 0x4, "G_CULL_FRONT": 0x200, "G_CULL_BACK": 0x400, "G_FOG": 0x10000,
            "G_LIGHTING": 0x20000, "G_TEXTURE_GEN": 0x40000, "G_TEXTURE_GEN_LINEAR": 0x80000,
            "G_SHADING_SMOOTH": 0x200000, "G_CLIPPING": 0x800000}
RENDER = {0xC8112078: ("G_RM_FOG_SHADE_A", "G_RM_AA_ZB_OPA_SURF2"),
          0xC8113078: ("G_RM_FOG_SHADE_A", "G_RM_AA_ZB_TEX_EDGE2")}
# texture resource types
TEX_RGBA16, TEX_CI4, TEX_CI8 = 2, 3, 4


def pick(table, index, zero):
    return table[index] if index < len(table) else zero


def combine(w0, w1):
    def color_abd(v, one):
        return CC_A[v] if v < 6 else ("G_CCMUX_1" if v == 6 and one else "G_CCMUX_0")

    def color_c(v):
        return CC_C[v] if v < len(CC_C) else "G_CCMUX_0"

    def alpha_abd(v):
        return AC[v] if v < 6 else ("G_ACMUX_1" if v == 6 else "G_ACMUX_0")

    def alpha_c(v):
        return ["G_ACMUX_LOD_FRACTION", "G_ACMUX_TEXEL0", "G_ACMUX_TEXEL1", "G_ACMUX_PRIMITIVE", "G_ACMUX_SHADE",
                "G_ACMUX_ENVIRONMENT", "G_ACMUX_PRIM_LOD_FRAC", "G_ACMUX_0"][v]

    values = dict(
        A0=color_abd((w0 >> 20) & 0xF, True), B0=color_abd((w1 >> 28) & 0xF, False),
        C0=color_c((w0 >> 15) & 0x1F), D0=color_abd((w1 >> 15) & 7, True),
        Aa0=alpha_abd((w0 >> 12) & 7), Ab0=alpha_abd((w1 >> 12) & 7), Ac0=alpha_c((w0 >> 9) & 7),
        Ad0=alpha_abd((w1 >> 9) & 7),
        A1=color_abd((w0 >> 5) & 0xF, True), B1=color_abd((w1 >> 24) & 0xF, False), C1=color_c(w0 & 0x1F),
        D1=color_abd((w1 >> 6) & 7, True),
        Aa1=alpha_abd((w1 >> 21) & 7), Ab1=alpha_abd((w1 >> 3) & 7), Ac1=alpha_c((w1 >> 18) & 7),
        Ad1=alpha_abd(w1 & 7))
    return tag("SetCombineLERP", **values)


def tag(name, **attrs):
    return "<%s%s/>" % (name, "".join(' %s="%s"' % (k, v) for k, v in attrs.items()))


def texture_resource(kind, width, height, data):
    header = struct.pack("<BBBBIIQI", 0, 0, 0, 0, 0x4F544558, 1, 0xDEADBEEFDEADBEEF, 0).ljust(64, b"\0")
    return header + struct.pack("<IIIIffI", kind, width, height, 0, 1.0, 1.0, len(data)) + data


class Converter:
    def __init__(self, data, name):
        self.b = data
        self.base = "%s/%s" % (name, ADULT)
        self.files = {}
        self.done = {}
        self.unknown = set()

    def u32(self, o):
        return struct.unpack(">I", self.b[o:o + 4])[0]

    def manifest(self):
        i = self.b.find(b"!PlayAsManifest0")
        if i < 0:
            raise SystemExit("not a PlayAs zobj (no !PlayAsManifest0)")
        i += 16
        count = struct.unpack(">H", self.b[i:i + 2])[0]
        i += 2
        pieces = {}
        for _ in range(count):
            end = self.b.index(b"\0", i)
            pieces[self.b[i:end].decode()] = self.u32(end + 1) & 0xFFFFFF
            i = end + 5
        return pieces

    def skeleton(self):
        """Flex skeleton header: limb table pointer, limb count 21, display list count."""
        for o in range(0, len(self.b) - 12, 4):
            p = self.u32(o)
            if p >> 24 != 6 or self.b[o + 4:o + 8] != b"\x15\0\0\0":
                continue
            table = p & 0xFFFFFF
            if table + 84 > len(self.b):
                continue
            pointers = [self.u32(table + 4 * k) for k in range(21)]
            if all(x >> 24 == 6 for x in pointers):
                limbs = [struct.unpack(">hhhBBII", self.b[x & 0xFFFFFF:(x & 0xFFFFFF) + 16]) for x in pointers]
                return limbs, self.b[o + 8]
        raise SystemExit("no 21 limb skeleton found")

    def texture(self, offset, kind, width, height):
        name = "tex_%06X_%dx%d_%d" % (offset, width, height, kind)
        size = width * height * 2 if kind == TEX_RGBA16 else width * height if kind == TEX_CI8 else width * height // 2
        self.files[self.base + name] = texture_resource(kind, width, height, self.b[offset:offset + size])
        return self.base + name

    def texture_shape(self, at):
        """What the texture set at command `at` is: looks ahead for how it gets loaded and drawn."""
        tile = None
        for o in range(at + 8, min(at + 8 * 16, len(self.b)), 8):
            w0, w1 = self.u32(o), self.u32(o + 4)
            op = w0 >> 24
            if op in (0xFD, 0xDF):  # the next texture: what follows belongs to it
                break
            if op == 0xF0:  # palette load
                return TEX_RGBA16, ((w1 >> 14) & 0x3FF) + 1, 1
            if op == 0xF5 and (w1 >> 24) & 7 == 0:
                tile = ((w0 >> 21) & 7, (w0 >> 19) & 3, (w1 >> 4) & 0xF, (w1 >> 14) & 0xF)
            if op == 0xF2 and tile is not None:
                width = ((((w1 >> 12) & 0xFFF) - ((w0 >> 12) & 0xFFF)) >> 2) + 1
                height = (((w1 & 0xFFF) - (w0 & 0xFFF)) >> 2) + 1
                break
        else:
            return None
        if tile is None:
            return None
        fmt, size, mask_s, mask_t = tile
        if op != 0xF2:  # no tile size of its own: the wrap masks give it
            width, height = 1 << mask_s, 1 << mask_t
        if fmt == 2:
            return TEX_CI4 if size == 0 else TEX_CI8, width, height
        return TEX_RGBA16, width, height

    def display_list(self, offset):
        if offset in self.done:
            return self.done[offset]
        name = self.base + "dl_%06X" % offset
        self.done[offset] = name
        out = []
        o = offset
        vertex_count = 0
        while True:
            w0, w1 = self.u32(o), self.u32(o + 4)
            op = w0 >> 24
            if op == 0xDF:
                break
            if op == 0x01:
                count = (w0 >> 12) & 0xFF
                first = ((w0 >> 1) & 0x7F) - count
                if w1 >> 24 != 6:
                    self.unknown.add("vertices outside the object")
                else:
                    vtx = "%s_vtx_%d" % (name, vertex_count)
                    vertex_count += 1
                    rows = []
                    for k in range(count):
                        x, y, z, _, s, t, r, g, bl, a = struct.unpack_from(">hhhHhhBBBB", self.b, (w1 & 0xFFFFFF) + 16 * k)
                        rows.append(tag("Vtx", X=x, Y=y, Z=z, S=s, T=t, R=r, G=g, B=bl, A=a))
                    self.files[vtx] = ('<Vertex Version="0">\n\t' + "\n\t".join(rows) + "\n</Vertex>\n").encode()
                    out.append(tag("LoadVertices", Path=vtx, VertexBufferIndex=first, VertexOffset=0, Count=count))
            elif op == 0x05:
                out.append(tag("Triangle1", V00=((w0 >> 16) & 0xFF) // 2, V01=((w0 >> 8) & 0xFF) // 2,
                               V02=(w0 & 0xFF) // 2))
            elif op == 0x06:
                for w in (w0, w1):
                    out.append(tag("Triangle1", V00=((w >> 16) & 0xFF) // 2, V01=((w >> 8) & 0xFF) // 2,
                                   V02=(w & 0xFF) // 2))
            elif op == 0xDE:
                if w1 >> 24 == 6:
                    out.append(tag("CallDisplayList", Path=self.display_list(w1 & 0xFFFFFF)))
                else:
                    self.unknown.add("call into segment %d" % (w1 >> 24))
                if (w0 >> 16) & 1:
                    break
            elif op == 0xDA:
                out.append(tag("Matrix", Path=">0x%08X" % w1, Param="G_MTX_LOAD"))
            elif op == 0xFD:
                segment = w1 >> 24
                # the face textures come through segments 8 (eyes) and 9 (mouth); PlayAs objects keep them at
                # the vanilla offsets, so the face is fixed on the first one of each
                target = {6: w1 & 0xFFFFFF, 8: 0, 9: 0x4000}.get(segment)
                shape = None if target is None else self.texture_shape(o)
                if shape is None:
                    self.unknown.add("texture without a known shape (segment %d)" % segment)
                else:
                    out.append(tag("SetTextureImage", Path=self.texture(target, *shape), Format=FMT[(w0 >> 21) & 7],
                                   Size=SIZ[(w0 >> 19) & 3], Width=(w0 & 0xFFF) + 1))
            elif op == 0xF5:
                cms, cmt = (w1 >> 8) & 3, (w1 >> 18) & 3

                def mirror(v):
                    return "G_TX_MIRROR" if v & 1 else "G_TX_NOMIRROR"

                def clamp(v):
                    return "G_TX_CLAMP" if v & 2 else "G_TX_WRAP"

                out.append(tag("SetTile", Format=FMT[(w0 >> 21) & 7], Size=SIZ[(w0 >> 19) & 3],
                               Line=(w0 >> 9) & 0x1FF, TMem=w0 & 0x1FF, Tile=(w1 >> 24) & 7,
                               Palette=(w1 >> 20) & 0xF, Cms0=mirror(cms), Cms1=clamp(cms), Cmt0=mirror(cmt),
                               Cmt1=clamp(cmt), MaskS=(w1 >> 4) & 0xF, ShiftS=w1 & 0xF, MaskT=(w1 >> 14) & 0xF,
                               ShiftT=(w1 >> 10) & 0xF))
            elif op == 0xF3:
                out.append(tag("LoadBlock", Tile=(w1 >> 24) & 7, Uls=(w0 >> 12) & 0xFFF, Ult=w0 & 0xFFF,
                               Lrs=(w1 >> 12) & 0xFFF, Dxt=w1 & 0xFFF))
            elif op == 0xF0:
                out.append(tag("LoadTLUTCmd", Tile=(w1 >> 24) & 7, Count=(w1 >> 14) & 0x3FF))
            elif op == 0xF2:
                out.append(tag("SetTileSize", T=(w1 >> 24) & 7, Uls=(w0 >> 12) & 0xFFF, Ult=w0 & 0xFFF,
                               Lrs=(w1 >> 12) & 0xFFF, Lrt=w1 & 0xFFF))
            elif op in (0xE6, 0xE7, 0xE8):
                out.append(tag({0xE6: "LoadSync", 0xE7: "PipeSync", 0xE8: "TileSync"}[op]))
            elif op == 0xFC:
                out.append(combine(w0, w1))
            elif op == 0xD9:
                for command, bits in (("ClearGeometryMode", ~w0 & 0xFFFFFF), ("SetGeometryMode", w1)):
                    flags = {k: 1 for k, v in GEOMETRY.items() if bits & v}
                    if flags:
                        out.append(tag(command, **flags))
            elif op == 0xD7:
                out.append(tag("Texture", S=w1 >> 16, T=w1 & 0xFFFF, Level=(w0 >> 11) & 7, Tile=(w0 >> 8) & 7,
                               On=(w0 >> 1) & 0x7F))
            elif op == 0xFA:
                out.append(tag("SetPrimColor", M=(w0 >> 8) & 0xFF, L=w0 & 0xFF, R=w1 >> 24, G=(w1 >> 16) & 0xFF,
                               B=(w1 >> 8) & 0xFF, A=w1 & 0xFF))
            elif op == 0xFB:
                out.append(tag("SetEnvColor", R=w1 >> 24, G=(w1 >> 16) & 0xFF, B=(w1 >> 8) & 0xFF, A=w1 & 0xFF))
            elif op == 0xE3 and (w0 & 0xFFFF) == 0x1001:
                out.append(tag("SetTextureLUT", Mode={0x8000: "G_TT_RGBA16", 0xC000: "G_TT_IA16"}.get(w1, "G_TT_NONE")))
            elif op == 0xE2 and (w0 & 0xFFFF) == 0x001C and w1 in RENDER:
                out.append(tag("SetRenderMode", Mode1=RENDER[w1][0], Mode2=RENDER[w1][1]))
            else:
                self.unknown.add("command %08X %08X" % (w0, w1))
            o += 8
        out.append("<EndDisplayList/>")
        self.files[name] = ('<DisplayList Version="0">\n\t' + "\n\t".join(out) + "\n</DisplayList>\n").encode()
        return name

    def alias(self, vanilla_name, offset):
        target = self.display_list(offset)
        self.files[self.base + vanilla_name] = ('<DisplayList Version="0">\n\t%s\n\t<EndDisplayList/>\n</DisplayList>\n'
                                                % tag("CallDisplayList", Path=target)).encode()

    def run(self):
        pieces = self.manifest()
        limbs, dlist_count = self.skeleton()
        limb_paths = []
        for index, (x, y, z, child, sibling, near, _far) in enumerate(limbs):
            dl = self.display_list(near & 0xFFFFFF) if near >> 24 == 6 else "gEmptyDL"
            path = self.base + "gLinkAdultSkelLimb_%03d" % index
            limb_paths.append(path)
            self.files[path] = ('<SkeletonLimb Version="0" Type="Standard" LegTransX="%d" LegTransY="%d" LegTransZ="%d" '
                                'ChildIndex="%d" SiblingIndex="%d" DisplayList1="%s"/>\n'
                                % (x, y, z, child, sibling, dl)).encode()
        rows = "".join('\n\t' + tag("SkeletonLimb", Path=p) for p in limb_paths)
        self.files[self.base + "gLinkAdultSkel"] = (
            '<Skeleton Version="0" Type="Flex" LimbCount="21" DisplayListCount="%d">%s\n</Skeleton>\n'
            % (dlist_count, rows)).encode()
        for piece, names in PIECES.items():
            if piece in pieces:
                for vanilla in names:
                    self.alias(vanilla, pieces[piece])
        return self.files


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    source, target, name = sys.argv[1:]
    with open(source, "rb") as f:
        converter = Converter(f.read(), name)
    files = converter.run()
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as z:
        for path in sorted(files):
            z.writestr(path, files[path])
    print("%s: %d resources" % (target, len(files)))
    for problem in sorted(converter.unknown):
        print("skipped:", problem)


if __name__ == "__main__":
    main()
