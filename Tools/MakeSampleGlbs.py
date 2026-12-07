#!/usr/bin/env python3
"""
Writes three small sample .glb files for testing "My 3D models" (BT-52 / card 51):

    Sample Box.glb          2 x 4 x 3 m box          (a normal-sized model: placed at real size)
    Sample Pyramid.glb      1.5 m pyramid            (below the 3 m floor: placed auto-scaled up)
    Sample Twin Towers.glb  two towers, 24 m wide    (two nodes in one model)

Standard library only (struct, json, math, pathlib) - no packages, no network, no assets from anywhere.
Models are glTF 2.0, metres, Y-up, counter-clockwise outward triangles, one flat-shaded material each:
exactly the subset TwinArchitect's own importer reads (no textures, animations, skins or extensions).

Usage:
    python Tools/MakeSampleGlbs.py [output_folder]        default: Saved/SampleModels
Then in the app: My 3D models -> Import model -> pick one of the files.
"""
import json
import math
import struct
import sys
from pathlib import Path

GLB_MAGIC = 0x46546C67      # "glTF"
CHUNK_JSON = 0x4E4F534A     # "JSON"
CHUNK_BIN = 0x004E4942      # "BIN\0"


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def normalise(v):
    n = math.sqrt(dot(v, v))
    return (v[0] / n, v[1] / n, v[2] / n) if n > 0 else (0.0, 1.0, 0.0)


class Mesh:
    """Flat-shaded triangle soup: every triangle owns its 3 vertices, so normals are exact."""

    def __init__(self):
        self.positions = []
        self.normals = []
        self.indices = []

    def add_triangle(self, a, b, c, interior):
        """Adds (a, b, c) wound so that its normal points away from `interior` (a point inside the solid)."""
        n = normalise(cross(sub(b, a), sub(c, a)))
        centre = ((a[0] + b[0] + c[0]) / 3, (a[1] + b[1] + c[1]) / 3, (a[2] + b[2] + c[2]) / 3)
        if dot(n, sub(centre, interior)) < 0:      # facing inwards: flip the winding
            b, c = c, b
            n = (-n[0], -n[1], -n[2])
        base = len(self.positions)
        self.positions += [a, b, c]
        self.normals += [n, n, n]
        self.indices += [base, base + 1, base + 2]

    def add_quad(self, a, b, c, d, interior):
        self.add_triangle(a, b, c, interior)
        self.add_triangle(a, c, d, interior)


def box(width, height, depth, x=0.0, z=0.0):
    """Axis-aligned box standing on y = 0, centred on (x, z). Sizes in metres."""
    hx, hz = width / 2, depth / 2
    p = [(x + sx * hx, y, z + sz * hz) for y in (0.0, height) for sz in (-1, 1) for sx in (-1, 1)]
    # p index = (y?4:0) + (sz>0?2:0) + (sx>0?1:0)
    mesh = Mesh()
    inside = (x, height / 2, z)
    faces = [(0, 1, 3, 2), (4, 5, 7, 6), (0, 1, 5, 4), (2, 3, 7, 6), (0, 2, 6, 4), (1, 3, 7, 5)]
    for f in faces:
        mesh.add_quad(p[f[0]], p[f[1]], p[f[2]], p[f[3]], inside)
    return mesh


def pyramid(width, height, depth):
    hx, hz = width / 2, depth / 2
    corners = [(-hx, 0.0, -hz), (hx, 0.0, -hz), (hx, 0.0, hz), (-hx, 0.0, hz)]
    apex = (0.0, height, 0.0)
    inside = (0.0, height / 4, 0.0)
    mesh = Mesh()
    mesh.add_quad(corners[0], corners[1], corners[2], corners[3], inside)          # base
    for i in range(4):
        mesh.add_triangle(corners[i], corners[(i + 1) % 4], apex, inside)           # sides
    return mesh


def merge(meshes):
    out = Mesh()
    for m in meshes:
        base = len(out.positions)
        out.positions += m.positions
        out.normals += m.normals
        out.indices += [i + base for i in m.indices]
    return out


def pad4(data, fill):
    return data + fill * ((4 - len(data) % 4) % 4)


def build_glb(meshes_by_node, colour, name):
    """meshes_by_node: list of (Mesh, (tx, ty, tz)) - one glTF node (and mesh) each."""
    bin_blob = bytearray()
    buffer_views, accessors, gltf_meshes, nodes = [], [], [], []

    def add_view(blob, target):
        buffer_views.append({"buffer": 0, "byteOffset": len(bin_blob), "byteLength": len(blob), "target": target})
        bin_blob.extend(blob)
        bin_blob.extend(b"\x00" * ((4 - len(bin_blob) % 4) % 4))
        return len(buffer_views) - 1

    for mesh, translation in meshes_by_node:
        if len(mesh.positions) > 65535:
            raise ValueError("sample meshes are tiny; 16-bit indices are enough")
        pos = b"".join(struct.pack("<3f", *p) for p in mesh.positions)
        nrm = b"".join(struct.pack("<3f", *n) for n in mesh.normals)
        idx = pad4(b"".join(struct.pack("<H", i) for i in mesh.indices), b"\x00")
        pos_view = add_view(pos, 34962)
        nrm_view = add_view(nrm, 34962)
        idx_view = add_view(idx, 34963)
        mins = [min(p[a] for p in mesh.positions) for a in range(3)]
        maxs = [max(p[a] for p in mesh.positions) for a in range(3)]
        accessors.append({"bufferView": pos_view, "componentType": 5126, "count": len(mesh.positions), "type": "VEC3", "min": mins, "max": maxs})
        accessors.append({"bufferView": nrm_view, "componentType": 5126, "count": len(mesh.normals), "type": "VEC3"})
        accessors.append({"bufferView": idx_view, "componentType": 5123, "count": len(mesh.indices), "type": "SCALAR"})
        a = len(accessors) - 3
        gltf_meshes.append({"primitives": [{"attributes": {"POSITION": a, "NORMAL": a + 1}, "indices": a + 2, "material": 0, "mode": 4}]})
        node = {"mesh": len(gltf_meshes) - 1, "name": f"{name} part {len(nodes) + 1}"}
        if any(translation):
            node["translation"] = list(translation)
        nodes.append(node)

    doc = {
        "asset": {"version": "2.0", "generator": "TwinArchitect MakeSampleGlbs.py"},
        "scene": 0,
        "scenes": [{"nodes": list(range(len(nodes)))}],
        "nodes": nodes,
        "meshes": gltf_meshes,
        "materials": [{"name": name, "pbrMetallicRoughness": {"baseColorFactor": list(colour), "metallicFactor": 0.0, "roughnessFactor": 0.8}}],
        "accessors": accessors,
        "bufferViews": buffer_views,
        "buffers": [{"byteLength": len(bin_blob)}],
    }
    json_chunk = pad4(json.dumps(doc, separators=(",", ":")).encode("utf-8"), b" ")
    bin_chunk = pad4(bytes(bin_blob), b"\x00")
    total = 12 + 8 + len(json_chunk) + 8 + len(bin_chunk)
    return (struct.pack("<III", GLB_MAGIC, 2, total)
            + struct.pack("<II", len(json_chunk), CHUNK_JSON) + json_chunk
            + struct.pack("<II", len(bin_chunk), CHUNK_BIN) + bin_chunk)


def check_glb(blob):
    """Cheap self-check of what we wrote: header, lengths, JSON parses, accessor counts match the bytes."""
    magic, version, length = struct.unpack_from("<III", blob, 0)
    assert magic == GLB_MAGIC and version == 2 and length == len(blob), "bad GLB header"
    json_len, json_type = struct.unpack_from("<II", blob, 12)
    assert json_type == CHUNK_JSON and json_len % 4 == 0
    doc = json.loads(blob[20:20 + json_len].decode("utf-8"))
    bin_off = 20 + json_len
    bin_len, bin_type = struct.unpack_from("<II", blob, bin_off)
    assert bin_type == CHUNK_BIN and bin_off + 8 + bin_len == len(blob)
    assert doc["buffers"][0]["byteLength"] <= bin_len
    for acc in doc["accessors"]:
        view = doc["bufferViews"][acc["bufferView"]]
        per = {"VEC3": 12, "SCALAR": 2}[acc["type"]]
        assert acc["count"] * per <= view["byteLength"], "accessor larger than its view"
    return doc


def main():
    out_dir = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent.parent / "Saved" / "SampleModels"
    out_dir.mkdir(parents=True, exist_ok=True)
    samples = {
        "Sample Box.glb": ([(box(2.0, 3.0, 4.0), (0, 0, 0))], (0.78, 0.80, 0.84, 1.0), "Box"),
        "Sample Pyramid.glb": ([(pyramid(1.5, 1.5, 1.5), (0, 0, 0))], (0.85, 0.55, 0.20, 1.0), "Pyramid"),
        "Sample Twin Towers.glb": ([(box(6.0, 40.0, 6.0), (-9.0, 0, 0)), (box(6.0, 55.0, 6.0), (9.0, 0, 0))], (0.30, 0.55, 0.80, 1.0), "Tower"),
    }
    for file_name, (parts, colour, name) in samples.items():
        blob = build_glb(parts, colour, name)
        doc = check_glb(blob)
        (out_dir / file_name).write_bytes(blob)
        triangles = sum(a["count"] for a in doc["accessors"] if a["type"] == "SCALAR") // 3
        print(f"wrote {out_dir / file_name}  ({len(blob)} bytes, {triangles} triangles)")


if __name__ == "__main__":
    main()
