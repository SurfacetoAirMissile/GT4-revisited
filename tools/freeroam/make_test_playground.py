#!/usr/bin/env python3
"""Generate a small, dependency-free GT4R custom-map test bundle."""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
import struct
from pathlib import Path


MATERIALS = ["paved", "dirt", "gravel", "grass", "wet", "barrier"]
COLORS = {
    "paved": [0.20, 0.22, 0.24, 1.0],
    "dirt": [0.48, 0.30, 0.14, 1.0],
    "gravel": [0.48, 0.46, 0.40, 1.0],
    "grass": [0.20, 0.40, 0.17, 1.0],
    "wet": [0.12, 0.24, 0.34, 1.0],
    "barrier": [0.82, 0.58, 0.12, 1.0],
}


def unit_normal(a: tuple[float, float, float], b: tuple[float, float, float], c: tuple[float, float, float]):
    ab = (b[0] - a[0], b[1] - a[1], b[2] - a[2])
    ac = (c[0] - a[0], c[1] - a[1], c[2] - a[2])
    n = (ab[1] * ac[2] - ab[2] * ac[1], ab[2] * ac[0] - ab[0] * ac[2], ab[0] * ac[1] - ab[1] * ac[0])
    length = math.sqrt(sum(x * x for x in n))
    if length < 1e-12:
        raise ValueError("playground contains a degenerate triangle")
    return tuple(x / length for x in n)


class Mesh:
    def __init__(self, material: str):
        self.material = material
        self.positions: list[tuple[float, float, float]] = []
        self.normals: list[tuple[float, float, float]] = []
        self.indices: list[int] = []

    def quad(self, points: list[tuple[float, float, float]]):
        normal = unit_normal(points[0], points[1], points[2])
        base = len(self.positions)
        self.positions.extend(points)
        self.normals.extend([normal] * 4)
        self.indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])


def rectangle(mesh: Mesh, x0: float, z0: float, x1: float, z1: float, height, nx: int = 1, nz: int = 1):
    for iz in range(nz):
        za, zb = z0 + (z1 - z0) * iz / nz, z0 + (z1 - z0) * (iz + 1) / nz
        for ix in range(nx):
            xa, xb = x0 + (x1 - x0) * ix / nx, x0 + (x1 - x0) * (ix + 1) / nx
            mesh.quad([(xa, height(za), za), (xa, height(zb), zb), (xb, height(zb), zb), (xb, height(za), za)])


def playground_meshes():
    ground = {
        name: Mesh(name)
        for name in MATERIALS
        if name != "barrier"
    }

    # Main asphalt skidpad with surface patches around the outside.
    rectangle(ground["paved"], -25, -25, 25, 25, lambda _z: 0.0, 4, 4)
    rectangle(ground["dirt"], 25, -20, 55, 20, lambda _z: 0.0, 2, 2)
    rectangle(ground["grass"], -55, -20, -25, 20, lambda _z: 0.0, 2, 2)
    rectangle(ground["gravel"], -25, -55, -5, -25, lambda _z: 0.0, 2, 3)
    rectangle(ground["wet"], -5, -55, 5, -25, lambda _z: 0.0, 1, 3)
    rectangle(ground["gravel"], 5, -55, 25, -25, lambda _z: 0.0, 2, 3)

    # A shallow jump ramp and raised landing, joined to the skidpad at z=25.
    ramp_top = 8.0
    ramp_slope = ramp_top / 30.0
    rectangle(ground["paved"], -12, 25, 12, 55, lambda z: ramp_slope * (z - 25), 3, 12)
    rectangle(ground["paved"], -12, 55, 12, 70, lambda _z: ramp_top, 3, 3)

    barrier = Mesh("barrier")
    corners = [(-80.0, -80.0), (80.0, -80.0), (80.0, 80.0), (-80.0, 80.0)]
    for i, (x0, z0) in enumerate(corners):
        x1, z1 = corners[(i + 1) % len(corners)]
        barrier.quad([(x0, 0.0, z0), (x1, 0.0, z1), (x1, 2.0, z1), (x0, 2.0, z0)])

    return [mesh for mesh in ground.values() if mesh.indices] + [barrier]


def glb(meshes: list[Mesh], visual: bool) -> bytes:
    binary = bytearray()
    views = []
    accessors = []
    primitives = []

    def append_view(data: bytes, target: int) -> int:
        while len(binary) & 3:
            binary.append(0)
        offset = len(binary)
        binary.extend(data)
        views.append({"buffer": 0, "byteOffset": offset, "byteLength": len(data), "target": target})
        return len(views) - 1

    for mesh in meshes:
        positions = b"".join(struct.pack("<3f", *p) for p in mesh.positions)
        normals = b"".join(struct.pack("<3f", *n) for n in mesh.normals)
        index_type = "<H" if len(mesh.positions) <= 65535 else "<I"
        component_type = 5123 if len(mesh.positions) <= 65535 else 5125
        indices = b"".join(struct.pack(index_type, i) for i in mesh.indices)

        position_view = append_view(positions, 34962)
        normal_view = append_view(normals, 34962)
        index_view = append_view(indices, 34963)
        position_accessor = len(accessors)
        accessors.append({
            "bufferView": position_view,
            "componentType": 5126,
            "count": len(mesh.positions),
            "type": "VEC3",
            "min": [min(p[i] for p in mesh.positions) for i in range(3)],
            "max": [max(p[i] for p in mesh.positions) for i in range(3)],
        })
        normal_accessor = len(accessors)
        accessors.append({"bufferView": normal_view, "componentType": 5126, "count": len(mesh.normals), "type": "VEC3"})
        index_accessor = len(accessors)
        accessors.append({"bufferView": index_view, "componentType": component_type, "count": len(mesh.indices), "type": "SCALAR"})
        primitives.append({
            "attributes": {"POSITION": position_accessor, "NORMAL": normal_accessor},
            "indices": index_accessor,
            "material": MATERIALS.index(mesh.material),
            "mode": 4,
        })

    materials = []
    for name in MATERIALS:
        material = {"name": name}
        if visual:
            material["pbrMetallicRoughness"] = {
                "baseColorFactor": COLORS[name],
                "metallicFactor": 0.0,
                "roughnessFactor": 0.92 if name != "wet" else 0.25,
            }
            if name == "barrier":
                material["doubleSided"] = True
        materials.append(material)

    document = {
        "asset": {"version": "2.0", "generator": "GT4R test playground"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0}],
        "meshes": [{"name": "test-playground", "primitives": primitives}],
        "materials": materials,
        "buffers": [{"byteLength": len(binary)}],
        "bufferViews": views,
        "accessors": accessors,
    }
    json_chunk = json.dumps(document, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
    json_chunk += b" " * (-len(json_chunk) % 4)
    binary += b"\0" * (-len(binary) % 4)
    total = 12 + 8 + len(json_chunk) + 8 + len(binary)
    return b"".join([
        b"glTF",
        struct.pack("<II", 2, total),
        struct.pack("<I", len(json_chunk)),
        b"JSON",
        json_chunk,
        struct.pack("<I", len(binary)),
        b"BIN\0",
        binary,
    ])


def create_bundle(destination: Path, force: bool):
    map_id = destination.name
    if not re.fullmatch(r"[a-z0-9][a-z0-9_-]{0,63}", map_id):
        raise ValueError("the output directory name must be a valid lowercase map ID")
    expected = [destination / name for name in ("map.json", "collision.glb", "visual.glb")]
    if not force and any(path.exists() for path in expected):
        raise FileExistsError("bundle files already exist; pass --force to replace them")

    meshes = playground_meshes()
    collision = glb([mesh for mesh in meshes if mesh.material != "barrier"], visual=False)
    visual = glb(meshes, visual=True)
    manifest = {
        "id": map_id,
        "name": "Free-roam Test Playground",
        "version": 1,
        "collision_hash": hashlib.sha256(collision).hexdigest(),
        "spawns": [{"pos": [0, 0, 0], "heading": 0}],
        "walls": [{"closed": True, "points": [[-80, 0, -80], [80, 0, -80], [80, 0, 80], [-80, 0, 80]]}],
        "materials": {
            "paved": {"surface": 0},
            "dirt": {"surface": 2},
            "gravel": {"surface": 3},
            "grass": {"surface": 4},
            "wet": {"surface": 0, "wet": True},
        },
        "reset_y": -15,
        "sky": {
            "background_color": [0.31, 0.49, 0.70],
            "sun_direction": [0.35, -1.0, 0.25],
            "sun_color": [1.0, 0.95, 0.84],
            "ambient_color": [0.40, 0.43, 0.48],
            "fog_color": [0.60, 0.69, 0.78],
            "fog_start": 450,
            "fog_end": 900,
        },
    }
    destination.mkdir(parents=True, exist_ok=True)
    (destination / "map.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    (destination / "collision.glb").write_bytes(collision)
    (destination / "visual.glb").write_bytes(visual)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path, help="bundle directory (its final component becomes map.json id)")
    parser.add_argument("--force", action="store_true", help="replace map.json and the two GLB files if present")
    args = parser.parse_args()
    try:
        create_bundle(args.destination, args.force)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(f"Created {args.destination.resolve()}")


if __name__ == "__main__":
    main()
