"""Parser for sm64coopdx DynOS .bin actor files (geo layouts, display lists, vertices, textures, lights)."""
import struct, zlib

MAGIC = b"DYNOSBIN"
FUNCTION_CODE = 0x434E5546
POINTER_CODE = 0x52544E50
LUA_VAR_CODE = 0x5641554C
TEX_REF_CODE = None  # resolved below

(DT_NONE, DT_LIGHT, DT_TEXTURE, DT_VERTEX, DT_DISPLAY_LIST, DT_GEO_LAYOUT, DT_ANIM_VALUE, DT_ANIM_INDEX,
 DT_ANIMATION, DT_ANIM_TABLE, DT_GFXDYNCMD, DT_COLLISION, DT_LEVEL_SCRIPT, DT_MACRO_OBJECT, DT_TRAJECTORY,
 DT_MOVTEX, DT_MOVTEXQC, DT_ROOMS, DT_LIGHT_T, DT_AMBIENT_T, DT_TEXTURE_LIST, DT_TEXTURE_RAW,
 DT_BEHAVIOR_SCRIPT, DT_UNUSED, DT_LIGHT_0) = range(25)


class Reader:
    def __init__(self, data):
        self.d = data
        self.o = 0

    def u8(self):
        v = self.d[self.o]; self.o += 1; return v

    def s8(self):
        v = struct.unpack_from('<b', self.d, self.o)[0]; self.o += 1; return v

    def s16(self):
        v = struct.unpack_from('<h', self.d, self.o)[0]; self.o += 2; return v

    def u32(self):
        v = struct.unpack_from('<I', self.d, self.o)[0]; self.o += 4; return v

    def s32(self):
        v = struct.unpack_from('<i', self.d, self.o)[0]; self.o += 4; return v

    def f32(self):
        v = struct.unpack_from('<f', self.d, self.o)[0]; self.o += 4; return v

    def raw(self, n):
        v = self.d[self.o:self.o + n]; self.o += n; return v

    def string(self):
        n = self.u8()
        return self.raw(n).decode('latin1') if n else ''


def decompress(raw):
    assert raw[:8] == MAGIC, 'not a DYNOS bin'
    size = struct.unpack_from('<Q', raw, 8)[0]
    out = zlib.decompress(raw[16:])
    assert len(out) == size
    return out


class Ptr:
    """Reference to a named node (+ offset)."""
    def __init__(self, name, off=0):
        self.name, self.off = name, off

    def __repr__(self):
        return 'Ptr(%s+%d)' % (self.name, self.off)


class Func:
    def __init__(self, index):
        self.index = index

    def __repr__(self):
        return 'Func(%d)' % self.index


def read_pointer(r, value):
    if value == POINTER_CODE:
        name = r.string()
        off = r.u32()
        return Ptr(name, off)
    if value == FUNCTION_CODE:
        return Func(r.s32())
    if value == LUA_VAR_CODE:
        return Ptr('LUA:' + r.string())
    return None


def parse(path_or_bytes):
    if isinstance(path_or_bytes, (bytes, bytearray)):
        raw = bytes(path_or_bytes)
    else:
        raw = open(path_or_bytes, 'rb').read()
    r = Reader(decompress(raw))
    g = dict(lights={}, textures={}, vertices={}, dls={}, geos={}, texlists={}, order=[])
    while r.o < len(r.d):
        t = r.u8()
        if t == DT_LIGHT:
            name = r.string()
            g['lights'][name] = r.raw(24)
        elif t == DT_LIGHT_0:
            name = r.string()
            g['lights'][name] = r.raw(8 + 16 - 8)  # Lights0 = ambient only (8 bytes padded)
        elif t == DT_LIGHT_T:
            name = r.string(); r.raw(12)
        elif t == DT_AMBIENT_T:
            name = r.string(); r.raw(8)
        elif t == DT_TEXTURE:
            name = r.string()
            save = r.o
            code = r.u32()
            if code == 0x52584554:  # TEX_REF_CODE: duplicate of another texture
                g['textures'][name] = ('ref', r.string())
            else:
                r.o = save
                ln = r.s32()
                g['textures'][name] = r.raw(ln) if ln > 0 else b''
        elif t == DT_TEXTURE_LIST:
            name = r.string()
            n = r.u32()
            lst = []
            for _ in range(n):
                v = r.u32()
                lst.append(read_pointer(r, v))
            g['texlists'][name] = lst
        elif t == DT_VERTEX:
            name = r.string()
            n = r.u32()
            verts = []
            f32 = False
            i = 0
            while i < n:
                if i == 0 and not f32:
                    sv = struct.unpack_from('<hhh', r.d, r.o)
                    if sv == (0x3346, 0x5632, 0x5854):
                        r.o += 16  # sentinel vertex announces float positions
                        f32 = True
                        n -= 1
                        continue
                if f32:
                    pos = (r.f32(), r.f32(), r.f32())
                else:
                    pos = (r.s16(), r.s16(), r.s16())
                flag = r.s16(); tc0 = r.s16(); tc1 = r.s16()
                nx, ny, nz = r.s8(), r.s8(), r.s8()
                a = r.u8()
                if not f32 and i == 0 and (pos[0] == -0x8000 and pos[1] == 0 and False):
                    pass
                verts.append((pos, tc0, tc1, (nx, ny, nz), a))
                i += 1
            g['vertices'][name] = verts
        elif t == DT_DISPLAY_LIST:
            name = r.string()
            n = r.u32()
            cmds = []
            for _ in range(n):
                w0 = r.u32(); w1 = r.u32()
                p = read_pointer(r, w1) if w1 in (POINTER_CODE, FUNCTION_CODE, LUA_VAR_CODE) else None
                cmds.append((w0, p if p is not None else w1))
            g['dls'][name] = cmds
        elif t == DT_GEO_LAYOUT:
            name = r.string()
            n = r.u32()
            words = []
            for _ in range(n):
                v = r.u32()
                p = read_pointer(r, v) if v in (POINTER_CODE, FUNCTION_CODE, LUA_VAR_CODE) else None
                words.append(p if p is not None else v)
            g['geos'][name] = words
        else:
            break
        g['order'].append((t, name if t != 0 else ''))
    g['_end'] = (r.o, len(r.d))
    return g
