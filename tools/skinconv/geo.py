"""Interpret a DynOS geo layout (rest pose) into a flat list of drawn parts."""
import math
import numpy as np
from dynos import Ptr, Func

NOARG = {0x01: 1, 0x03: 1, 0x04: 1, 0x05: 1, 0x06: 1, 0x07: 1, 0x08: 3, 0x09: 1, 0x0b: 1, 0x0c: 1, 0x0d: 2,
         0x0e: 2, 0x0f: 5, 0x13: 3, 0x15: 2, 0x16: 2, 0x17: 1, 0x18: 2, 0x19: 2, 0x1a: 2, 0x1c: 3, 0x1e: 2,
         0x20: 2, 0x23: 2, 0x00: 2, 0x02: 2}


def cmd_len(words, i):
    w = words[i]
    c = w & 0xFF
    layer = (w >> 8) & 0xFF
    dl = bool(layer & 0x80)
    if c == 0x10:
        return 4 + (1 if dl else 0)
    if c in (0x11, 0x12, 0x14, 0x1d):
        return 2 + (1 if dl else 0)
    if c == 0x0a:
        return 3 if ((w >> 8) & 0xFF) else 2
    if c == 0x1f:
        return 7
    return NOARG.get(c, 1)


def s16(v):
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def rot_xyz(rx, ry, rz):
    u = math.pi / 32768.0
    sx, cx = math.sin(rx * u), math.cos(rx * u)
    sy, cy = math.sin(ry * u), math.cos(ry * u)
    sz, cz = math.sin(rz * u), math.cos(rz * u)
    Rx = np.array([[1, 0, 0], [0, cx, -sx], [0, sx, cx]])
    Ry = np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
    Rz = np.array([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]])
    return Rz @ Ry @ Rx


def mat(t=(0, 0, 0), R=None, s=1.0):
    m = np.eye(4)
    if R is not None:
        m[:3, :3] = R
    m[:3, :3] *= s
    m[:3, 3] = t
    return m


class Node:
    def __init__(self, words):
        self.words = words
        self.cmd = words[0] & 0xFF
        self.kids = []


def parse_tree(words):
    """Return list of top-level nodes (siblings); children attached on OPEN/CLOSE."""
    i = 0
    stack = [[]]
    last = None
    while i < len(words):
        n = cmd_len(words, i)
        node = Node(words[i:i + n])
        i += n
        c = node.cmd
        if c == 0x04:  # open: following nodes are children of last
            if last is None:
                last = Node([0x0b])
                stack[-1].append(last)
            stack.append(last.kids)
        elif c == 0x05:
            if len(stack) > 1:
                stack.pop()
            last = None
        elif c in (0x01, 0x03):
            break
        else:
            stack[-1].append(node)
            last = node
    return stack[0]


class Part:
    def __init__(self, dl, M, layer, node_path):
        self.dl, self.M, self.layer, self.path = dl, M, layer, node_path

    def __repr__(self):
        return 'Part(%s)' % self.dl


class Interp:
    def __init__(self, g):
        self.g = g
        self.parts = []
        self.asm = []

    def run_geo(self, name, M, path):
        words = self.g['geos'][name]
        tree = parse_tree(words)
        self.run_nodes(tree, M, path, switch=False)

    def run_nodes(self, nodes, M, path, switch):
        for k, node in enumerate(nodes):
            if switch and k > 0:
                break
            self.run_node(node, M, path)

    def run_node(self, node, M, path):
        w = node.words
        c = node.cmd
        layer = (w[0] >> 8) & 0x7F
        dlflag = bool((w[0] >> 8) & 0x80)
        Mn = M
        dl = None
        if c == 0x13:
            x = s16(w[0] >> 16); y = s16(w[1]); z = s16(w[1] >> 16)
            Mn = M @ mat((x, y, z))
            dl = w[2]
        elif c == 0x10:
            t = (s16(w[1]), s16(w[1] >> 16), s16(w[2]))
            r = (s16(w[2] >> 16), s16(w[3]), s16(w[3] >> 16))
            Mn = M @ mat(t, rot_xyz(*r))
            if dlflag:
                dl = w[4]
        elif c == 0x11:
            x = s16(w[0] >> 16); y = s16(w[1]); z = s16(w[1] >> 16)
            Mn = M @ mat((x, y, z))
            if dlflag:
                dl = w[2]
        elif c == 0x12:
            r = (s16(w[0] >> 16), s16(w[1]), s16(w[1] >> 16))
            Mn = M @ mat((0, 0, 0), rot_xyz(*r))
            if dlflag:
                dl = w[2]
        elif c == 0x14:
            x = s16(w[0] >> 16); y = s16(w[1]); z = s16(w[1] >> 16)
            Mn = M @ mat((x, y, z))
            if dlflag:
                dl = w[2]
        elif c == 0x1d:
            s = w[1] / 65536.0
            Mn = M @ mat((0, 0, 0), None, s)
            if dlflag:
                dl = w[2]
        elif c == 0x15:
            dl = w[1]
        elif c in (0x18, 0x23):
            self.asm.append((path, w[1]))
        elif c == 0x02 or c == 0x00:
            tgt = w[1]
            if isinstance(tgt, Ptr) and tgt.name in self.g['geos']:
                self.run_geo(tgt.name, M, path)
            return
        if isinstance(dl, Ptr):
            self.parts.append(Part(dl.name, Mn, layer, tuple(path)))
        sw = (c == 0x0e)
        if node.kids:
            self.run_nodes(node.kids, Mn, path + ((c, dl.name if isinstance(dl, Ptr) else None),), sw)
