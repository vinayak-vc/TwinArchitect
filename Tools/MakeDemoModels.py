#!/usr/bin/env python3
"""
Writes the 16 demo models shipped with TwinArchitect's built-in demo preset (Doha demo district).

Every model is generated here from code: no third-party assets, no network, nothing licensed. They are glTF 2.0
binaries (.glb) in metres, Y up, counter-clockwise outward triangles, several flat-colour materials each - exactly the
subset TwinArchitect's own importer reads (no textures, animations or extensions).

    python Tools/MakeDemoModels.py [output_folder]       default: Content/Data/Demo/Models

The names, ids and the layout that places them are in Source/TwinArchitect/Demo/TADemoPreset.cpp: keep the file
names below in step with its model table (the "Demo.Models" automation tests check that every file exists and parses).
Standard library only. The output is deterministic: running it twice writes identical files.
"""
import json
import math
import struct
import sys
from pathlib import Path

GLB_MAGIC = 0x46546C67
CHUNK_JSON = 0x4E4F534A
CHUNK_BIN = 0x004E4942


# --------------------------------------------------------------------------------------------- small vector maths
def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def norm(v):
    n = math.sqrt(dot(v, v))
    return (v[0] / n, v[1] / n, v[2] / n) if n > 1e-12 else (0.0, 1.0, 0.0)


class Xf:
    """Rotation about X, then Y (degrees), then a translation. Applied to points and (rotation only) to normals."""

    def __init__(self, at=(0.0, 0.0, 0.0), rx=0.0, ry=0.0):
        self.at = at
        cx, sx = math.cos(math.radians(rx)), math.sin(math.radians(rx))
        cy, sy = math.cos(math.radians(ry)), math.sin(math.radians(ry))
        self.cx, self.sx, self.cy, self.sy = cx, sx, cy, sy

    def rot(self, v):
        x, y, z = v
        y, z = y * self.cx - z * self.sx, y * self.sx + z * self.cx          # about X
        x, z = x * self.cy + z * self.sy, -x * self.sy + z * self.cy         # about Y
        return (x, y, z)

    def point(self, p):
        return add(self.rot(p), self.at)

    def normal(self, n):
        return self.rot(n)


IDENT = Xf()


# --------------------------------------------------------------------------------------------- the mesh builder
class Model:
    def __init__(self, name):
        self.name = name
        self.materials = []          # (name, rgba)
        self.prims = {}              # material index -> [positions, normals, indices]

    def mat(self, name, rgb, alpha=1.0):
        self.materials.append((name, (rgb[0], rgb[1], rgb[2], alpha)))
        return len(self.materials) - 1

    def tri(self, m, a, b, c, na=None, nb=None, nc=None):
        g = cross(sub(b, a), sub(c, a))
        if dot(g, g) < 1e-14:
            return                                           # degenerate
        flat = norm(g)
        if na is None:
            na = nb = nc = flat
        elif dot(g, add(add(na, nb), nc)) < 0:               # wound against its own normals: flip
            b, c = c, b
            nb, nc = nc, nb
        pos, nrm, idx = self.prims.setdefault(m, [[], [], []])
        base = len(pos)
        pos += [a, b, c]
        nrm += [na, nb, nc]
        idx += [base, base + 1, base + 2]

    def quad(self, m, a, b, c, d, n=None):
        if n is None:
            n = norm(cross(sub(b, a), sub(c, a)))
        self.tri(m, a, b, c, n, n, n)
        self.tri(m, a, c, d, n, n, n)

    # ---- solids ----
    def prism(self, m, poly, y0, y1, xf=IDENT, caps=True):
        """Extrudes a convex polygon [(x, z)...] from y0 to y1. Flat shaded."""
        n = len(poly)
        cxp = sum(p[0] for p in poly) / n
        czp = sum(p[1] for p in poly) / n
        for i in range(n):
            (x0, z0), (x1, z1) = poly[i], poly[(i + 1) % n]
            a, b = (x0, y0, z0), (x1, y0, z1)
            c, d = (x1, y1, z1), (x0, y1, z0)
            mid = ((x0 + x1) / 2 - cxp, 0.0, (z0 + z1) / 2 - czp)
            nrm = norm(cross(sub(b, a), sub(d, a)))
            if dot(nrm, mid) < 0:
                nrm = (-nrm[0], -nrm[1], -nrm[2])
            self.quad(m, xf.point(a), xf.point(b), xf.point(c), xf.point(d), xf.normal(nrm))
        if caps:
            for y, ny in ((y1, 1.0), (y0, -1.0)):
                nrm = xf.normal((0.0, ny, 0.0))
                for i in range(n):
                    (x0, z0), (x1, z1) = poly[i], poly[(i + 1) % n]
                    self.tri(m, xf.point((cxp, y, czp)), xf.point((x0, y, z0)), xf.point((x1, y, z1)), nrm, nrm, nrm)

    def box(self, m, cx, y0, cz, sx, sy, sz, xf=IDENT):
        """Box standing on y0, centred on (cx, cz)."""
        hx, hz = sx / 2, sz / 2
        self.prism(m, [(cx - hx, cz - hz), (cx + hx, cz - hz), (cx + hx, cz + hz), (cx - hx, cz + hz)], y0, y0 + sy, xf)

    def lathe(self, m, profile, segs=20, xf=IDENT, smooth_deg=40.0):
        """Surface of revolution about the Y axis. profile = [(radius, y)...] traversed so its normals point outward:
        bottom centre -> out -> up -> in to the top centre (walls go up, a bottom cap goes out, a top cap goes in)."""
        seg_n = []
        for i in range(len(profile) - 1):
            (r0, y0), (r1, y1) = profile[i], profile[i + 1]
            seg_n.append(norm((y1 - y0, -(r1 - r0), 0.0)))      # (radial, y) normal of the segment
        cos_limit = math.cos(math.radians(smooth_deg))
        ends = []
        for i in range(len(profile) - 1):
            n0, n1 = seg_n[i], seg_n[i]
            if i > 0 and dot(seg_n[i - 1], seg_n[i]) > cos_limit:
                n0 = norm(add(seg_n[i - 1], seg_n[i]))
            if i < len(profile) - 2 and dot(seg_n[i], seg_n[i + 1]) > cos_limit:
                n1 = norm(add(seg_n[i], seg_n[i + 1]))
            ends.append((n0, n1))

        def ring(r, y, nr, ny, k):
            th = 2 * math.pi * k / segs
            c, s = math.cos(th), math.sin(th)
            return xf.point((r * c, y, r * s)), xf.normal((nr * c, ny, nr * s))

        for i in range(len(profile) - 1):
            (r0, y0), (r1, y1) = profile[i], profile[i + 1]
            n0, n1 = ends[i]
            for k in range(segs):
                p00, q00 = ring(r0, y0, n0[0], n0[1], k)
                p01, q01 = ring(r0, y0, n0[0], n0[1], k + 1)
                p10, q10 = ring(r1, y1, n1[0], n1[1], k)
                p11, q11 = ring(r1, y1, n1[0], n1[1], k + 1)
                if r0 > 1e-9:
                    self.tri(m, p00, p01, p11, q00, q01, q11)
                if r1 > 1e-9:
                    self.tri(m, p00, p11, p10, q00, q11, q10)

    def cyl(self, m, r, y0, y1, cx=0.0, cz=0.0, segs=16, xf=IDENT, caps=True):
        prof = [(0.0, y0), (r, y0), (r, y1), (0.0, y1)] if caps else [(r, y0), (r, y1)]
        self.lathe(m, prof, segs, xf_chain(xf, cx, cz))

    def cone(self, m, r0, r1, y0, y1, cx=0.0, cz=0.0, segs=16, xf=IDENT):
        prof = [(0.0, y0), (r0, y0), (r1, y1)] + ([(0.0, y1)] if r1 > 1e-9 else [])
        self.lathe(m, prof, segs, xf_chain(xf, cx, cz))

    def sphere(self, m, r, cx, cy, cz, segs=14, rings=8, sy=1.0, xf=IDENT):
        prof = [(0.0, cy - r * sy)]
        for i in range(1, rings):
            a = -math.pi / 2 + math.pi * i / rings
            prof.append((r * math.cos(a), cy + r * sy * math.sin(a)))
        prof.append((0.0, cy + r * sy))
        self.lathe(m, prof, segs, xf_chain(xf, cx, cz), smooth_deg=89.0)

    def dome(self, m, r, y0, cx=0.0, cz=0.0, segs=20, rings=6, sy=1.0, xf=IDENT):
        prof = [(0.0, y0), (r, y0)]
        for i in range(1, rings + 1):
            a = (math.pi / 2) * i / rings
            prof.append((r * math.cos(a), y0 + r * sy * math.sin(a)))
        self.lathe(m, prof, segs, xf_chain(xf, cx, cz), smooth_deg=60.0)

    def strip(self, m, left, right, flip=False):
        """A ribbon between two polylines of equal length (leaves, sails)."""
        for i in range(len(left) - 1):
            a, b, c, d = left[i], right[i], right[i + 1], left[i + 1]
            self.quad(m, a, b, c, d) if not flip else self.quad(m, a, d, c, b)

    # ---- output ----
    def triangle_count(self):
        return sum(len(p[2]) for p in self.prims.values()) // 3

    def glb(self):
        bin_blob = bytearray()
        views, accessors, primitives = [], [], []

        def add_view(blob, target):
            views.append({"buffer": 0, "byteOffset": len(bin_blob), "byteLength": len(blob), "target": target})
            bin_blob.extend(blob)
            bin_blob.extend(b"\x00" * ((4 - len(bin_blob) % 4) % 4))
            return len(views) - 1

        used = sorted(self.prims)
        remap = {m: i for i, m in enumerate(used)}
        for m in used:
            pos, nrm, idx = self.prims[m]
            if len(pos) > 4_000_000:
                raise ValueError("too many vertices")
            pv = add_view(b"".join(struct.pack("<3f", *p) for p in pos), 34962)
            nv = add_view(b"".join(struct.pack("<3f", *norm(n)) for n in nrm), 34962)
            iv = add_view(b"".join(struct.pack("<I", i) for i in idx), 34963)
            mins = [min(p[a] for p in pos) for a in range(3)]
            maxs = [max(p[a] for p in pos) for a in range(3)]
            base = len(accessors)
            accessors.append({"bufferView": pv, "componentType": 5126, "count": len(pos), "type": "VEC3", "min": mins, "max": maxs})
            accessors.append({"bufferView": nv, "componentType": 5126, "count": len(nrm), "type": "VEC3"})
            accessors.append({"bufferView": iv, "componentType": 5125, "count": len(idx), "type": "SCALAR"})
            primitives.append({"attributes": {"POSITION": base, "NORMAL": base + 1}, "indices": base + 2, "material": remap[m], "mode": 4})
        materials = []
        for m in used:
            name, rgba = self.materials[m]
            entry = {"name": name, "pbrMetallicRoughness": {"baseColorFactor": list(rgba), "metallicFactor": 0.0, "roughnessFactor": 0.85}}
            if rgba[3] < 0.999:
                entry["alphaMode"] = "BLEND"
            materials.append(entry)
        doc = {
            "asset": {"version": "2.0", "generator": "TwinArchitect MakeDemoModels.py"},
            "scene": 0, "scenes": [{"nodes": [0]}],
            "nodes": [{"mesh": 0, "name": self.name}],
            "meshes": [{"name": self.name, "primitives": primitives}],
            "materials": materials, "accessors": accessors, "bufferViews": views,
            "buffers": [{"byteLength": len(bin_blob)}],
        }
        js = json.dumps(doc, separators=(",", ":")).encode("utf-8")
        js += b" " * ((4 - len(js) % 4) % 4)
        bn = bytes(bin_blob) + b"\x00" * ((4 - len(bin_blob) % 4) % 4)
        total = 12 + 8 + len(js) + 8 + len(bn)
        return (struct.pack("<III", GLB_MAGIC, 2, total) + struct.pack("<II", len(js), CHUNK_JSON) + js
                + struct.pack("<II", len(bn), CHUNK_BIN) + bn)


def xf_chain(xf, cx, cz):
    """The transform xf followed by a local shift (cx, 0, cz) applied BEFORE it."""
    out = Xf()
    out.cx, out.sx, out.cy, out.sy = xf.cx, xf.sx, xf.cy, xf.sy
    out.at = add(xf.at, xf.rot((cx, 0.0, cz)))
    return out


def ngon(n, r, rot=0.0, cx=0.0, cz=0.0):
    return [(cx + r * math.cos(math.radians(rot) + 2 * math.pi * k / n), cz + r * math.sin(math.radians(rot) + 2 * math.pi * k / n)) for k in range(n)]


def lerp(a, b, t):
    return a + (b - a) * t


# --------------------------------------------------------------------------------------------- the models
def date_palm():
    m = Model("Date Palm")
    bark, bark_dark, leaf, leaf_dark, dates = m.mat("Bark", (0.43, 0.31, 0.20)), m.mat("Bark ring", (0.33, 0.23, 0.15)), \
        m.mat("Frond", (0.20, 0.47, 0.17)), m.mat("Frond shade", (0.14, 0.36, 0.13)), m.mat("Dates", (0.62, 0.33, 0.10))
    top = 8.2
    for i in range(16):                                   # trunk: stacked, slightly tapering and leaning rings
        y0, y1 = top * i / 16, top * (i + 1) / 16
        r0, r1 = lerp(0.34, 0.22, i / 16), lerp(0.34, 0.22, (i + 1) / 16)
        lean = Xf((0.35 * (i / 16) ** 2 * 1.4, 0, 0))
        m.lathe(bark if i % 2 == 0 else bark_dark, [(0.0, y0), (r0, y0), (r1 + 0.03, (y0 + y1) / 2), (r1, y1), (0.0, y1)], 10, lean)
    crown = (0.35 * 1.4, top, 0.0)
    m.sphere(dates, 0.34, crown[0], top - 0.1, 0.0, 10, 6)
    for k in range(14):                                   # fronds: drooping arched leaflet ribbons
        ang = 360.0 * k / 14 + (k % 2) * 8
        length = 3.7 + (k % 3) * 0.35
        rise = 1.8 + (k % 2) * 0.5
        left, right = [], []
        steps = 8
        for s in range(steps + 1):
            t = s / steps
            outward = length * t
            h = rise * t - 2.1 * t * t
            width = 0.55 * math.sin(math.pi * min(1.0, t * 0.95 + 0.04)) + 0.03
            xf = Xf(crown, 0, -ang)
            cl = xf.point((outward, h + 0.05, -width))
            cr = xf.point((outward, h + 0.05, width))
            left.append(cl)
            right.append(cr)
        mid = [((a[0] + b[0]) / 2, (a[1] + b[1]) / 2 + 0.07, (a[2] + b[2]) / 2) for a, b in zip(left, right)]
        mat = leaf if k % 2 == 0 else leaf_dark
        m.strip(mat, left, mid)
        m.strip(mat, mid, right)
        m.strip(mat, left, mid, flip=True)
        m.strip(mat, mid, right, flip=True)
    return m


def ghaf_tree():
    m = Model("Ghaf Tree")
    bark, leaf, leaf2 = m.mat("Bark", (0.38, 0.28, 0.19)), m.mat("Canopy", (0.30, 0.46, 0.22)), m.mat("Canopy light", (0.38, 0.54, 0.27))
    m.lathe(bark, [(0.0, 0.0), (0.38, 0.0), (0.30, 1.2), (0.20, 2.6), (0.0, 2.6)], 10)
    for k in range(4):
        a = math.radians(90 * k + 25)
        m.lathe(bark, [(0.0, 0), (0.12, 0), (0.07, 1.4), (0.0, 1.4)], 6, Xf((0.15 * math.cos(a), 2.3, 0.15 * math.sin(a)), 0, 0))
        xf = Xf((0.1 * math.cos(a), 2.3, 0.1 * math.sin(a)), 28, -math.degrees(a))
        m.lathe(bark, [(0.0, 0), (0.10, 0), (0.06, 1.5), (0.0, 1.5)], 6, xf)
    m.sphere(leaf, 3.1, 0.0, 4.1, 0.0, 16, 7, 0.38)
    m.sphere(leaf2, 2.1, 0.4, 4.9, -0.3, 14, 6, 0.42)
    m.sphere(leaf, 1.6, -1.6, 4.0, 1.2, 12, 5, 0.5)
    return m


def street_lamp():
    m = Model("Street Lamp")
    steel, glow, base = m.mat("Pole", (0.34, 0.36, 0.39)), m.mat("Lamp", (1.0, 0.90, 0.62)), m.mat("Base", (0.22, 0.23, 0.25))
    m.lathe(base, [(0.0, 0.0), (0.30, 0.0), (0.26, 0.25), (0.14, 0.45), (0.0, 0.45)], 12)
    m.lathe(steel, [(0.0, 0.45), (0.11, 0.45), (0.07, 6.6), (0.0, 6.6)], 12)
    for i in range(5):                                    # the arm curves over the road
        t0, t1 = i / 5, (i + 1) / 5
        p0 = (1.7 * math.sin(t0 * math.pi / 2), 6.6 + 0.9 * (1 - math.cos(t0 * math.pi / 2)), 0.0)
        p1 = (1.7 * math.sin(t1 * math.pi / 2), 6.6 + 0.9 * (1 - math.cos(t1 * math.pi / 2)), 0.0)
        d = sub(p1, p0)
        ln = math.sqrt(dot(d, d))
        ang = math.degrees(math.atan2(d[0], d[1]))
        m.lathe(steel, [(0.0, 0.0), (0.06, 0.0), (0.05, ln), (0.0, ln)], 8, _tilt_z(p0, ang))
    m.box(steel, 1.75, 7.45, 0.0, 0.9, 0.12, 0.38)
    m.box(glow, 1.75, 7.38, 0.0, 0.7, 0.08, 0.30)
    return m


def _tilt_z(at, deg):
    """A transform that tilts the Y axis towards +X by deg (rotation about Z), expressed with the X/Y-only Xf."""
    x = Xf(at)
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    x.rot = lambda v, c=c, s=s: (v[0] * c + v[1] * s, -v[0] * s + v[1] * c, v[2])
    return x


def park_bench():
    m = Model("Park Bench")
    wood, metal = m.mat("Slats", (0.55, 0.38, 0.22)), m.mat("Frame", (0.12, 0.13, 0.14))
    for i in range(5):
        m.box(wood, 0.0, 0.43, -0.20 + i * 0.10, 1.8, 0.05, 0.085)
    for i in range(3):
        m.box(wood, 0.0, 0.62 + i * 0.13, 0.26 - i * 0.04, 1.8, 0.09, 0.04, Xf((0, 0, 0), -12, 0))
    for sx in (-0.78, 0.78):
        m.box(metal, sx, 0.0, -0.18, 0.06, 0.45, 0.05)
        m.box(metal, sx, 0.0, 0.18, 0.06, 0.45, 0.05)
        m.box(metal, sx, 0.0, 0.28, 0.06, 0.88, 0.05, Xf((0, 0, 0), -12, 0))
        m.box(metal, sx, 0.40, 0.0, 0.06, 0.05, 0.5)
    return m


def garden_pavilion():
    m = Model("Garden Pavilion")
    white, roof, floor, gold = m.mat("Column", (0.93, 0.91, 0.86)), m.mat("Roof", (0.62, 0.28, 0.20)), m.mat("Floor", (0.76, 0.72, 0.66)), m.mat("Finial", (0.85, 0.70, 0.25))
    m.prism(floor, ngon(8, 3.3, 22.5), 0.0, 0.35)
    for p in ngon(8, 2.9, 22.5):
        m.cyl(white, 0.13, 0.35, 3.3, p[0], p[1], 10)
    m.prism(white, ngon(8, 3.05, 22.5), 3.3, 3.55)
    m.cone(roof, 3.9, 0.35, 3.55, 5.6, 0, 0, 8)
    m.cone(roof, 3.95, 3.85, 3.5, 3.6, 0, 0, 8)
    m.lathe(gold, [(0.0, 5.55), (0.12, 5.55), (0.06, 6.3), (0.0, 6.5)], 8)
    return m


def fountain():
    m = Model("Courtyard Fountain")
    stone, water, light = m.mat("Stone", (0.78, 0.74, 0.67)), m.mat("Water", (0.35, 0.62, 0.78), 0.72), m.mat("Stone light", (0.88, 0.85, 0.79))
    m.lathe(stone, [(0.0, 0.0), (3.6, 0.0), (3.6, 0.75), (3.25, 0.75), (3.25, 0.35), (0.0, 0.35)], 28)
    m.lathe(water, [(0.0, 0.58), (3.25, 0.58), (3.25, 0.62), (0.0, 0.62)], 28)
    m.lathe(light, [(0.0, 0.35), (0.55, 0.35), (0.40, 1.5), (0.30, 2.1), (0.0, 2.1)], 16)
    m.lathe(stone, [(0.0, 1.45), (1.7, 1.45), (1.7, 1.75), (1.45, 1.75), (1.35, 1.6), (0.0, 1.6)], 24)
    m.lathe(water, [(0.0, 1.62), (1.45, 1.66), (1.45, 1.7), (0.0, 1.7)], 24)
    m.lathe(light, [(0.0, 1.6), (0.28, 1.6), (0.2, 2.7), (0.0, 2.7)], 12)
    m.lathe(stone, [(0.0, 2.55), (0.75, 2.55), (0.75, 2.75), (0.6, 2.75), (0.5, 2.65), (0.0, 2.65)], 18)
    m.lathe(water, [(0.0, 2.66), (0.55, 2.68), (0.0, 3.3)], 12)
    return m


def cafe_kiosk():
    m = Model("Cafe Kiosk")
    wall, glass, roof, awn_a, awn_b, wood = m.mat("Wall", (0.92, 0.88, 0.78)), m.mat("Glass", (0.22, 0.38, 0.48)), m.mat("Roof", (0.25, 0.27, 0.30)), \
        m.mat("Awning", (0.78, 0.22, 0.18)), m.mat("Awning stripe", (0.95, 0.93, 0.88)), m.mat("Counter", (0.50, 0.35, 0.22))
    m.box(wall, 0, 0, 0, 4.4, 3.0, 3.2)
    m.box(glass, 0, 1.0, 1.62, 3.6, 1.4, 0.08)
    m.box(glass, 2.22, 1.0, 0, 0.08, 1.4, 2.4)
    m.box(glass, -2.22, 1.0, 0, 0.08, 1.4, 2.4)
    m.box(roof, 0, 3.0, 0, 5.2, 0.25, 4.0)
    m.box(wood, 0, 0.0, 1.9, 3.4, 1.0, 0.5)
    for i in range(8):
        m.box(awn_a if i % 2 == 0 else awn_b, -2.1 + i * 0.6 + 0.3, 2.35, 2.15, 0.6, 0.06, 1.2, Xf((0, 0, 0), -18, 0))
    return m


def mosque():
    m = Model("Neighbourhood Mosque")
    sand, dome_m, gold, dark, trim = m.mat("Wall", (0.88, 0.80, 0.66)), m.mat("Dome", (0.94, 0.93, 0.90)), m.mat("Gold", (0.84, 0.69, 0.25)), \
        m.mat("Windows", (0.20, 0.27, 0.33)), m.mat("Trim", (0.75, 0.66, 0.50))
    m.box(sand, 0, 0, 0, 16.0, 7.0, 14.0)
    m.box(trim, 0, 7.0, 0, 16.6, 0.5, 14.6)
    m.box(sand, 0, 0, 7.6, 6.0, 5.0, 2.4)                 # entrance portico
    m.box(dark, 0, 0.0, 8.85, 3.0, 3.6, 0.1)
    m.box(trim, 0, 5.0, 7.6, 6.4, 0.4, 2.8)
    for sx in (-6.0, -3.0, 3.0, 6.0):                     # window row on the front, two on each side
        m.box(dark, sx, 2.3, 7.03, 1.1, 2.6, 0.08)
    for sz in (-4.0, -0.5, 3.0):
        for side in (-1, 1):
            m.box(dark, side * 8.03, 2.3, sz, 0.08, 2.6, 1.2)
    m.prism(sand, ngon(16, 5.2), 7.5, 9.6)
    m.dome(dome_m, 5.4, 9.5, 0, 0, 24, 8, 1.0)
    m.lathe(gold, [(0.0, 14.8), (0.25, 14.8), (0.12, 16.2), (0.0, 16.8)], 10)
    for cx, cz in ((-4.2, -3.4), (4.2, -3.4)):            # two small corner domes
        m.dome(dome_m, 1.5, 7.5, cx, cz, 14, 5, 0.9)
    mx, mz = 9.6, 6.2                                     # the minaret
    m.box(sand, mx, 0, mz, 2.6, 15.0, 2.6)
    m.box(trim, mx, 15.0, mz, 3.5, 0.5, 3.5)
    m.box(sand, mx, 15.5, mz, 1.9, 4.0, 1.9)
    m.dome(gold, 1.3, 19.5, mx, mz, 14, 5, 1.5)
    m.lathe(gold, [(0.0, 21.6), (0.1, 21.6), (0.05, 23.0), (0.0, 23.4)], 8, Xf((mx, 0, mz)))
    for i in range(5):
        m.box(dark, mx, 2.5 + i * 2.6, mz + 1.31, 0.5, 1.2, 0.05)
    return m


def family_villa():
    m = Model("Family Villa")
    wall, wall2, glass, slab, wood, stone = m.mat("Wall", (0.93, 0.89, 0.80)), m.mat("Wall accent", (0.78, 0.66, 0.50)), m.mat("Windows", (0.20, 0.30, 0.38)), \
        m.mat("Roof slab", (0.70, 0.70, 0.68)), m.mat("Door", (0.40, 0.27, 0.17)), m.mat("Paving", (0.80, 0.77, 0.70))
    m.box(stone, 0, 0, 0, 22.0, 0.15, 19.0)               # plot paving
    m.box(wall, -1.0, 0.15, 0.0, 14.0, 3.6, 11.0)
    m.box(wall, 1.0, 3.75, -0.5, 11.0, 3.4, 9.0)
    m.box(slab, 1.0, 7.15, -0.5, 11.8, 0.3, 9.8)
    m.box(slab, -1.0, 3.75, 0.0, 14.8, 0.25, 11.8)
    m.box(wall2, 4.2, 0.15, 5.9, 4.6, 3.6, 1.8)
    m.box(wall, 7.5, 0.15, -2.0, 0.3, 2.2, 14.0)           # garden wall
    for i in range(5):
        m.box(glass, -5.2 + i * 2.6, 0.9, 5.52, 1.6, 2.1, 0.08)
    for i in range(4):
        m.box(glass, -1.0 + i * 2.5, 4.5, 4.02, 1.6, 2.0, 0.08)
    for side in (-1, 1):
        m.box(glass, -1.0 + side * 7.03, 0.9, 0.0, 0.08, 2.1, 4.0)
    m.box(wood, 4.2, 0.15, 6.82, 1.6, 2.5, 0.08)
    for cx in (2.4, 6.0):
        m.cyl(wall2, 0.18, 0.15, 3.75, cx, 7.0, 10)
    m.box(slab, 4.2, 3.75, 6.2, 5.0, 0.2, 2.4)
    return m


def apartment_block():
    m = Model("Apartment Block")
    wall, glass, slab, accent, roof = m.mat("Wall", (0.82, 0.80, 0.76)), m.mat("Windows", (0.23, 0.33, 0.42)), m.mat("Slab", (0.66, 0.66, 0.64)), \
        m.mat("Balcony", (0.55, 0.57, 0.60)), m.mat("Roof", (0.40, 0.42, 0.45))
    w, d, floors, fh = 24.0, 14.0, 10, 3.4
    m.box(wall, 0, 0, 0, w, floors * fh, d)
    for f in range(floors):
        y = f * fh
        m.box(slab, 0, y, 0, w + 0.3, 0.25, d + 0.3)
        for i in range(6):
            x = -w / 2 + 2.0 + i * 3.9
            m.box(glass, x, y + 0.8, d / 2 + 0.03, 2.2, 1.9, 0.07)
            m.box(glass, x, y + 0.8, -d / 2 - 0.03, 2.2, 1.9, 0.07)
        for i in range(3):
            z = -d / 2 + 2.2 + i * 4.5
            m.box(glass, w / 2 + 0.03, y + 0.8, z, 0.07, 1.9, 1.8)
            m.box(glass, -w / 2 - 0.03, y + 0.8, z, 0.07, 1.9, 1.8)
        if f % 2 == 1:
            for i in range(3):
                m.box(accent, -w / 2 + 3.9 + i * 7.8, y, d / 2 + 0.8, 3.4, 0.2, 1.6)
                m.box(accent, -w / 2 + 3.9 + i * 7.8, y + 0.2, d / 2 + 1.5, 3.4, 0.9, 0.06)
    m.box(roof, 0, floors * fh, 0, w + 0.6, 0.6, d + 0.6)
    m.box(accent, -6.0, floors * fh + 0.6, 2.0, 5.0, 2.4, 4.0)
    m.cyl(roof, 1.6, floors * fh + 0.6, floors * fh + 3.0, 5.0, -2.0, 14)
    return m


def office_tower():
    m = Model("Office Tower")
    glass, frame, concrete, crown, spire = m.mat("Glass", (0.20, 0.42, 0.55)), m.mat("Frame", (0.75, 0.78, 0.81)), m.mat("Podium", (0.62, 0.62, 0.60)), \
        m.mat("Crown", (0.88, 0.90, 0.92)), m.mat("Spire", (0.80, 0.18, 0.15))
    m.box(concrete, 0, 0, 0, 46.0, 12.0, 40.0)
    m.box(glass, 0, 3.5, 20.05, 40.0, 5.0, 0.15)
    m.box(frame, 0, 12.0, 0, 47.0, 0.8, 41.0)
    floors, fh = 30, 4.0
    wd = 30.0
    for f in range(floors):
        y = 12.8 + f * fh
        taper = 0.0 if f < 18 else (f - 17) * 0.55
        w = wd - taper * 2
        m.box(glass, 0, y, 0, w, fh - 0.45, w)
        m.box(frame, 0, y + fh - 0.45, 0, w + 0.5, 0.45, w + 0.5)
    top = 12.8 + floors * fh
    m.box(crown, 0, top, 0, 14.0, 6.0, 14.0)
    m.cone(crown, 4.0, 0.6, top + 6.0, top + 12.0, 0, 0, 8)
    m.lathe(spire, [(0.0, top + 12.0), (0.25, top + 12.0), (0.08, top + 26.0), (0.0, top + 26.0)], 8)
    for sx in (-1, 1):
        for sz in (-1, 1):
            m.box(frame, sx * 15.0, 12.8, sz * 15.0, 0.5, floors * fh, 0.5)
    return m


def wind_turbine():
    m = Model("Wind Turbine")
    white, grey, blade = m.mat("Tower", (0.94, 0.95, 0.96)), m.mat("Nacelle", (0.80, 0.82, 0.84)), m.mat("Blade", (0.97, 0.97, 0.98))
    m.lathe(white, [(0.0, 0.0), (2.0, 0.0), (1.1, 78.0), (0.0, 78.0)], 20, smooth_deg=50)
    m.box(grey, 0.0, 78.0, 0.0, 4.0, 3.4, 11.0)
    m.sphere(white, 1.9, 0.0, 80.0, 5.8, 14, 8)
    for k in range(3):
        ang = 120.0 * k + 20.0
        pts = []
        for s in range(7):
            t = s / 6
            chord = lerp(2.6, 0.5, t) if t > 0.15 else lerp(1.4, 2.6, t / 0.15)
            pts.append((38.0 * t + 1.5, chord))
        # the blade is a flat tapered plate in the rotor plane (X, Y) with a little thickness in Z
        origin = (0.0, 80.0, 7.4)
        c, s = math.cos(math.radians(ang)), math.sin(math.radians(ang))
        top_l, top_r, bot_l, bot_r = [], [], [], []
        for r, chord in pts:
            cx, cy = -r * s, r * c                           # the blade's centre line, r metres from the hub
            nx, ny = c, s                                    # chord direction in the rotor plane
            top_l.append(add(origin, (cx - nx * chord / 2, cy - ny * chord / 2, 0.12)))
            top_r.append(add(origin, (cx + nx * chord / 2, cy + ny * chord / 2, 0.12)))
            bot_l.append(add(origin, (cx - nx * chord / 2, cy - ny * chord / 2, -0.05)))
            bot_r.append(add(origin, (cx + nx * chord / 2, cy + ny * chord / 2, -0.05)))
        m.strip(blade, top_l, top_r)
        m.strip(blade, bot_l, bot_r, flip=True)
        for i in range(len(pts) - 1):                        # leading and trailing edges
            m.quad(blade, top_l[i], bot_l[i], bot_l[i + 1], top_l[i + 1])
            m.quad(blade, top_r[i], top_r[i + 1], bot_r[i + 1], bot_r[i])
    return m


def solar_array():
    m = Model("Solar Array")
    panel, frame, post = m.mat("Panel", (0.10, 0.18, 0.36)), m.mat("Frame", (0.74, 0.76, 0.78)), m.mat("Post", (0.45, 0.47, 0.50))
    cols, rows = 8, 2
    for r in range(rows):
        for c in range(cols):
            cx, cz = -7.0 + c * 2.0, -2.1 + r * 4.2
            xf = Xf((0.0, 1.0, 0.0), -25, 0)
            m.box(frame, cx, 0.0, cz, 1.92, 0.07, 3.9, xf)
            m.box(panel, cx, 0.07, cz, 1.84, 0.03, 3.82, xf)
            for s in (-1, 1):
                m.box(post, cx + s * 0.7, 0.0, cz + 1.2, 0.07, 1.55, 0.07)
                m.box(post, cx + s * 0.7, 0.0, cz - 1.5, 0.07, 0.65, 0.07)
    return m


def city_bus():
    m = Model("City Bus")
    body, glass, stripe, tyre, hub, light = m.mat("Body", (0.93, 0.94, 0.95)), m.mat("Windows", (0.18, 0.27, 0.34)), m.mat("Stripe", (0.10, 0.40, 0.62)), \
        m.mat("Tyre", (0.08, 0.08, 0.09)), m.mat("Hub", (0.70, 0.72, 0.74)), m.mat("Lights", (1.0, 0.92, 0.65))
    L, W, H = 12.0, 2.55, 3.1
    m.box(body, 0, 0.45, 0, L, H - 0.45, W)
    m.box(stripe, 0, 0.45, 0, L + 0.03, 0.55, W + 0.03)
    for i in range(8):
        m.box(glass, -4.7 + i * 1.3, 1.55, W / 2 + 0.02, 1.15, 1.0, 0.04)
        m.box(glass, -4.7 + i * 1.3, 1.55, -W / 2 - 0.02, 1.15, 1.0, 0.04)
    m.box(glass, L / 2 + 0.02, 1.35, 0.0, 0.04, 1.4, W - 0.35)
    m.box(light, L / 2 + 0.02, 0.75, 0.9, 0.05, 0.22, 0.4)
    m.box(light, L / 2 + 0.02, 0.75, -0.9, 0.05, 0.22, 0.4)
    m.box(stripe, -0.5, H, 0, 3.2, 0.25, 1.8)
    for wx in (-3.6, 3.4):
        for side in (-1, 1):
            axis = Xf((wx, 0.5, side * (W / 2 + 0.05)), 90, 0)
            m.lathe(tyre, [(0.0, -0.17), (0.5, -0.17), (0.5, 0.17), (0.0, 0.17)], 16, axis)
            m.lathe(hub, [(0.0, 0.17), (0.27, 0.17), (0.0, 0.19)], 12, axis)
    return m


def water_tower():
    m = Model("Water Tower")
    white, band, dark, cap = m.mat("Shaft", (0.93, 0.92, 0.89)), m.mat("Band", (0.20, 0.45, 0.62)), m.mat("Base", (0.55, 0.55, 0.55)), m.mat("Cap", (0.82, 0.83, 0.85))
    m.lathe(dark, [(0.0, 0.0), (3.2, 0.0), (3.2, 0.8), (2.4, 0.8), (1.9, 1.0), (0.0, 1.0)], 24)
    m.lathe(white, [(0.0, 1.0), (1.9, 1.0), (1.45, 18.0), (0.0, 18.0)], 24, smooth_deg=50)
    m.lathe(white, [(0.0, 18.0), (1.6, 18.0), (4.8, 20.0), (7.0, 22.5), (7.4, 25.0), (7.0, 27.0), (0.0, 27.0)], 28, smooth_deg=50)
    m.lathe(band, [(7.38, 23.8), (7.45, 24.1), (7.45, 25.0), (7.38, 25.3)], 28)
    m.lathe(cap, [(0.0, 27.0), (7.0, 27.0), (5.0, 28.4), (2.0, 29.2), (0.0, 29.4)], 28, smooth_deg=50)
    m.lathe(dark, [(0.0, 29.4), (0.2, 29.4), (0.12, 32.0), (0.0, 32.0)], 8)
    return m


def bus_shelter():
    m = Model("Bus Shelter")
    frame, glass, roof, wood = m.mat("Frame", (0.30, 0.32, 0.35)), m.mat("Glass", (0.55, 0.75, 0.85), 0.35), m.mat("Roof", (0.14, 0.45, 0.62)), m.mat("Seat", (0.52, 0.36, 0.22))
    for x in (-2.4, 2.4):
        for z in (-0.9, 0.9):
            m.box(frame, x, 0.0, z, 0.1, 2.7, 0.1)
    m.box(roof, 0, 2.7, 0, 5.4, 0.18, 2.4)
    m.box(glass, 0, 0.3, -0.92, 4.7, 2.3, 0.04)
    m.box(glass, -2.42, 0.3, 0, 0.04, 2.3, 1.7)
    m.box(wood, 0, 0.45, -0.55, 3.0, 0.07, 0.5)
    m.box(frame, -1.3, 0.0, -0.55, 0.06, 0.45, 0.4)
    m.box(frame, 1.3, 0.0, -0.55, 0.06, 0.45, 0.4)
    return m


MODELS = [
    ("Date Palm.glb", date_palm),
    ("Ghaf Tree.glb", ghaf_tree),
    ("Street Lamp.glb", street_lamp),
    ("Park Bench.glb", park_bench),
    ("Garden Pavilion.glb", garden_pavilion),
    ("Courtyard Fountain.glb", fountain),
    ("Cafe Kiosk.glb", cafe_kiosk),
    ("Neighbourhood Mosque.glb", mosque),
    ("Family Villa.glb", family_villa),
    ("Apartment Block.glb", apartment_block),
    ("Office Tower.glb", office_tower),
    ("Wind Turbine.glb", wind_turbine),
    ("Solar Array.glb", solar_array),
    ("City Bus.glb", city_bus),
    ("Water Tower.glb", water_tower),
    ("Bus Shelter.glb", bus_shelter),
]


def check_glb(blob, name):
    """Self-check of what was written: header, lengths, JSON, accessor sizes, finite numbers, a real size."""
    magic, version, length = struct.unpack_from("<III", blob, 0)
    assert magic == GLB_MAGIC and version == 2 and length == len(blob), name
    json_len, json_type = struct.unpack_from("<II", blob, 12)
    assert json_type == CHUNK_JSON and json_len % 4 == 0
    doc = json.loads(blob[20:20 + json_len].decode("utf-8"))
    bin_off = 20 + json_len
    bin_len, bin_type = struct.unpack_from("<II", blob, bin_off)
    assert bin_type == CHUNK_BIN and bin_off + 8 + bin_len == len(blob)
    for acc in doc["accessors"]:
        view = doc["bufferViews"][acc["bufferView"]]
        per = {"VEC3": 12, "SCALAR": 4}[acc["type"]]
        assert acc["count"] * per <= view["byteLength"], name
        if "min" in acc:
            assert all(math.isfinite(v) for v in acc["min"] + acc["max"]), name
    pos = [a for a in doc["accessors"] if "min" in a]
    size = [max(a["max"][i] for a in pos) - min(a["min"][i] for a in pos) for i in range(3)]
    triangles = sum(a["count"] for a in doc["accessors"] if a["type"] == "SCALAR") // 3
    assert triangles > 12 and max(size) > 1.0, name
    return size, triangles


def main():
    out_dir = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent.parent / "Content" / "Data" / "Demo" / "Models"
    out_dir.mkdir(parents=True, exist_ok=True)
    total = 0
    for file_name, build in MODELS:
        model = build()
        blob = model.glb()
        size, triangles = check_glb(blob, file_name)
        (out_dir / file_name).write_bytes(blob)
        total += triangles
        print(f"{file_name:28s} {len(blob):8d} bytes {triangles:6d} triangles  {size[0]:6.1f} x {size[1]:6.1f} x {size[2]:6.1f} m")
    print(f"{len(MODELS)} models, {total} triangles -> {out_dir}")


if __name__ == "__main__":
    main()
