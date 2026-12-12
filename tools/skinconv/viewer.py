"""Tiny software renderer for OoT skin .o2r files (standing pose), used to eyeball conversions."""
import zipfile, re, struct, math, sys, io
import numpy as np
from PIL import Image, ImageDraw

GAME = r'test_env\client1\oot.o2r'


def attrs(tag):
    return dict(re.findall(r'(\w+)="([^"]*)"', tag))


class Pack:
    def __init__(self, path):
        self.z = zipfile.ZipFile(path)
        self.names = set(self.z.namelist())
        self.game = zipfile.ZipFile(GAME)
        self.gnames = set(self.game.namelist())
        self.cache = {}

    def read(self, name):
        if name.startswith('__OTR__'):
            name = name[7:]
        if name in self.names:
            return self.z.read(name)
        if name in self.gnames:
            return self.game.read(name)
        return None


def standing_pose():
    g = zipfile.ZipFile(GAME)
    a = g.read('objects/gameplay_keep/gPlayerAnim_link_normal_wait').decode('latin1')
    m = re.search(r'misc/link_animetion/[^"<> ]+', a)
    d = g.read(m.group(0))
    return list(struct.unpack_from('<%dh' % (3 + 3 * 22), d, 68))


def rotmat(rx, ry, rz):
    u = math.pi / 32768.0
    sx, cx = math.sin(rx * u), math.cos(rx * u)
    sy, cy = math.sin(ry * u), math.cos(ry * u)
    sz, cz = math.sin(rz * u), math.cos(rz * u)
    return np.array([[cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx, 0],
                     [sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx, 0],
                     [-sy, cy * sx, cy * cx, 0],
                     [0, 0, 0, 1]], dtype=float)


def trans(x, y, z):
    m = np.eye(4); m[:3, 3] = (x, y, z); return m


def decode_tex(data):
    """return (w,h,rgba ndarray) or None for OTEX resources."""
    if data is None or len(data) < 96 or data[4:8] != b'XETO':
        return None
    typ, w, h = struct.unpack_from('<III', data, 64)
    size = struct.unpack_from('<I', data, 88)[0]
    px = data[92:92 + size]
    if typ == 1:
        a = np.frombuffer(px, dtype=np.uint8).reshape(h, w, 4)
        return w, h, a
    if typ == 2:
        v = np.frombuffer(px, dtype='>u2').reshape(h, w).astype(np.uint32)
        r = ((v >> 11) & 31) * 255 // 31; g = ((v >> 6) & 31) * 255 // 31; b = ((v >> 1) & 31) * 255 // 31
        al = (v & 1) * 255
        return w, h, np.stack([r, g, b, al], -1).astype(np.uint8)
    return None


class Renderer:
    def __init__(self, path, adult=True, pose=None):
        self.p = Pack(path)
        self.adult = adult
        self.pose = pose or standing_pose()
        self.tris = []  # (verts3, color)
        self.texcache = {}

    def tag_iter(self, text):
        for m in re.finditer(r'<(\w+)([^>]*?)/?>', text):
            yield m.group(1), attrs(m.group(2))

    def vtx(self, path):
        if path in self.texcache:
            return self.texcache[path]
        d = self.p.read(path)
        out = []
        if d:
            for tag, a in self.tag_iter(d.decode('latin1')):
                if tag == 'Vtx':
                    out.append((float(a['X']), float(a['Y']), float(a['Z']), int(a['S']), int(a['T']),
                                int(a['R']), int(a['G']), int(a['B'])))
        self.texcache[path] = out
        return out

    def texcolor(self, path):
        key = 'T' + path
        if key in self.texcache:
            return self.texcache[key]
        res = None
        t = decode_tex(self.p.read(path)) if path and not path.startswith('>') else None
        if t:
            w, h, a = t
            op = a[..., 3] > 0
            if op.any():
                res = tuple(a[..., :3][op].mean(0) / 255.0)
        self.texcache[key] = res
        return res

    def run(self, path, M, st, depth=0):
        d = self.p.read(path)
        if d is None or depth > 12:
            return
        for tag, a in self.tag_iter(d.decode('latin1')):
            if tag == 'SetTextureImage':
                st['img'] = a.get('Path', '')
            elif tag in ('LoadBlock', 'LoadTile'):
                if st.get('img'):
                    st['tex'] = st['img']
            elif tag == 'SetPrimColor':
                st['prim'] = (int(a['R']) / 255, int(a['G']) / 255, int(a['B']) / 255)
            elif tag == 'SetEnvColor':
                st['env'] = (int(a['R']) / 255, int(a['G']) / 255, int(a['B']) / 255)
            elif tag == 'SetCombineLERP':
                s = ' '.join(a.values())
                st['uprim'] = 'PRIMITIVE' in s
                st['uenv'] = 'ENVIRONMENT' in s
                st['utex'] = 'TEXEL' in s
            elif tag == 'LoadVertices':
                vs = self.vtx(a['Path'])
                first = int(a['VertexOffset']); cnt = int(a['Count']); slot = int(a['VertexBufferIndex'])
                for i in range(cnt):
                    v = vs[first + i]
                    p = M @ np.array([v[0], v[1], v[2], 1.0])
                    nx, ny, nz = [(c - 256 if c > 127 else c) / 127.0 for c in v[5:8]]
                    n = M[:3, :3] @ np.array([nx, ny, nz])
                    st['buf'][slot + i] = (p[:3], n)
            elif tag in ('Triangle1', 'Triangles2'):
                sets = [(a['V00'], a['V01'], a['V02'])]
                if tag == 'Triangles2':
                    sets.append((a['V10'], a['V11'], a['V12']))
                for s in sets:
                    try:
                        vv = [st['buf'][int(i)] for i in s]
                    except KeyError:
                        continue
                    col = np.array([0.8, 0.8, 0.8])
                    if st.get('utex', True) and st.get('tex'):
                        c = self.texcolor(st['tex'])
                        if c is not None:
                            col = np.array(c)
                    if st.get('uprim'):
                        col = col * np.array(st.get('prim', (1, 1, 1)))
                    if st.get('uenv'):
                        col = col * np.array(st.get('env', (1, 1, 1)))
                    self.tris.append(([v[0] for v in vv], col, [v[1] for v in vv]))
            elif tag == 'CallDisplayList':
                pth = a.get('Path', '')
                if pth and not pth.startswith('>'):
                    self.run(pth, M, st, depth + 1)
            elif tag == 'EndDisplayList':
                return

    def build(self):
        pre = 'gLinkAdult' if self.adult else 'gLinkChild'
        objn = 'objects/object_link_boy/' if self.adult else 'objects/object_link_child/'
        names = [n for n in self.p.names if n.endswith(objn + pre + 'Skel')]
        sk = self.p.read(names[0]).decode()
        paths = re.findall(r'Path="([^"]+)"', sk)
        limbs = []
        for pth in paths:
            t = self.p.read(pth).decode()
            a = attrs(t)
            limbs.append(a)
        world = [None] * len(limbs)
        pose = self.pose
        def walk(i, parent):
            a = limbs[i]
            rot = pose[3 + 3 * i:6 + 3 * i]
            if i == 0:
                loc = trans(pose[0], pose[1], pose[2]) @ rotmat(*rot)
            else:
                loc = trans(int(a['LegTransX']), int(a['LegTransY']), int(a['LegTransZ'])) @ rotmat(*rot)
            world[i] = parent @ loc
            dl = a['DisplayList1']
            if dl and dl != 'gEmptyDL':
                st = {'buf': {}, 'tex': None, 'prim': (1, 1, 1), 'env': (0.12, 0.41, 0.1), 'utex': True}
                self.run(dl, world[i], st)
            c = int(a['ChildIndex']); s = int(a['SiblingIndex'])
            if c != 255: walk(c, world[i])
            if s != 255: walk(s, parent)
        walk(0, np.eye(4))
        self.limbs = limbs
        self.world = world

    def image(self, size=500, views=('front', 'side', 'top')):
        # OoT standing pose: Y up, +Z forward? Determine by projecting.
        tris = self.tris
        if not tris:
            return Image.new('RGB', (size, size), 'white')
        allp = np.array([p for t in tris for p in t[0]])
        lo, hi = allp.min(0), allp.max(0)
        ctr = (lo + hi) / 2
        ext = (hi - lo).max() * 1.05
        outs = []
        for view in views:
            im = Image.new('RGB', (size, size), (230, 230, 240))
            dr = ImageDraw.Draw(im)
            if view == 'front':   # looking along -Z : x right, y up
                proj = lambda p: (p[0], p[1], p[2]); depth_axis = 2
            elif view == 'side':
                proj = lambda p: (p[2], p[1], p[0])
            else:
                proj = lambda p: (p[0], p[2], p[1])
            order = sorted(range(len(tris)), key=lambda i: -np.mean([proj(p)[2] for p in tris[i][0]]) if view != 'front' else np.mean([p[2] for p in tris[i][0]]))
            light = np.array([0.3, 0.6, 0.7]); light /= np.linalg.norm(light)
            for i in order:
                ps, col, ns = tris[i]
                n = np.mean(ns, 0); ln = np.linalg.norm(n)
                sh = 0.55 + 0.45 * max(0, (n / ln) @ light) if ln > 1e-6 else 1
                c = tuple(int(255 * min(1, x * sh)) for x in col)
                pts = []
                for p in ps:
                    q = proj(p)
                    pts.append((size / 2 + (q[0] - proj(ctr)[0]) / ext * size, size / 2 - (q[1] - proj(ctr)[1]) / ext * size))
                dr.polygon(pts, fill=c)
            outs.append(im)
        W = Image.new('RGB', (size * len(outs), size))
        for i, o in enumerate(outs):
            W.paste(o, (i * size, 0))
        return W


if __name__ == '__main__':
    path = sys.argv[1]
    adult = (sys.argv[2] if len(sys.argv) > 2 else 'adult') == 'adult'
    out = sys.argv[3] if len(sys.argv) > 3 else 'view.png'
    r = Renderer(path, adult)
    r.build()
    print('triangles', len(r.tris))
    r.image(420).save(out)
