"""Recover authored material factors from a GLB into an existing DBM2 mesh.

The primitive order, vertex counts and colors must match. Geometry is copied
byte-for-byte. Usage: python tools/restore-dbmesh-materials.py source.glb existing.dbmesh output.dbmesh
"""
import json
import struct
import sys
from pathlib import Path


def restore(source, mesh):
    if source[:4] != b"glTF" or mesh[:4] != b"DBM2":
        raise ValueError("expected GLB and DBM2")
    size, kind = struct.unpack_from("<II", source, 12)
    if kind != 0x4E4F534A:
        raise ValueError("missing GLB JSON")
    gltf = json.loads(source[20:20 + size])
    vertices, batches = struct.unpack_from("<II", mesh, 4)
    offset = 12 + vertices * 32
    primitives = [p for m in gltf["meshes"] for p in m["primitives"]]
    if len(mesh) != offset + batches * 24 or len(primitives) != batches:
        raise ValueError("incompatible primitive count or mesh layout")
    output = bytearray(b"DBM3" + mesh[4:offset])
    for index, primitive in enumerate(primitives):
        batch = mesh[offset + index * 24:offset + (index + 1) * 24]
        _, count, *color = struct.unpack("<II4f", batch)
        material = gltf["materials"][primitive["material"]]
        pbr = material["pbrMetallicRoughness"]
        if count != gltf["accessors"][primitive["indices"]]["count"] or any(
            abs(a - b) >= 1e-6 for a, b in zip(color, pbr["baseColorFactor"])
        ):
            raise ValueError(f"primitive {index} does not match DBM2 batch")
        output += batch + struct.pack(
            "<5f", pbr.get("metallicFactor", 1), pbr.get("roughnessFactor", 1),
            *material.get("emissiveFactor", [0, 0, 0])
        )
    return output


if __name__ == "__main__":
    source, mesh, output = map(Path, sys.argv[1:])
    output.write_bytes(restore(source.read_bytes(), mesh.read_bytes()))
