"""Bake rigid cosmetic sections from Voyager's tracked, bind-pose citizen meshes.

Run from any directory with Python and NumPy. No Unreal editor is required.
The format is little endian TRF1, in the same order as VoyagerTraumaFX.cpp.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
from pathlib import Path

import numpy as np


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "Art" / "Characters" / "Generated"
TARGET = ROOT / "Content" / "CityData" / "trauma_fragments.bin"
MODELS = ("Guard", "Male", "Female")
SECTIONS = ("Skin", "Cloth", "Boots", "Hair", "Eyes")
PARTS = (
    ("neck01", None),
    ("upperarm01_L", "wrist_L"),
    ("upperarm01_R", "wrist_R"),
    ("upperleg01_L", "foot_L"),
    ("upperleg01_R", "foot_R"),
)
TYPES = {5126: "<f4", 5123: "<u2", 5125: "<u4"}
WIDTHS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


def ue(points):
    """After the -90 degree mesh yaw, glTF +Z faces actor +X."""
    return points[..., [2, 0, 1]] * np.array([1., -1., 1.])


def unit(v):
    return v / np.linalg.norm(v)


def model(name):
    doc = json.loads((SOURCE / f"Citizen{name}.gltf").read_text(encoding="utf8"))
    binary = (SOURCE / f"Citizen{name}.bin").read_bytes()
    if len(binary) != doc["buffers"][0]["byteLength"]:
        raise ValueError(f"Missing Citizen{name} geometry. Fetch the character Git LFS files first.")

    def read(index):
        a = doc["accessors"][index]
        view = doc["bufferViews"][a["bufferView"]]
        if "byteStride" in view or "sparse" in a or view["buffer"] != 0:
            raise ValueError("Expected packed character buffer views")
        shape = a["count"], WIDTHS[a["type"]]
        offset = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        return np.frombuffer(binary, TYPES[a["componentType"]], shape[0] * shape[1], offset).reshape(shape)

    nodes = doc["nodes"]
    skin = doc["skins"][0]
    joints = np.array(skin["joints"])
    inverse = read(skin["inverseBindMatrices"]).reshape((-1, 4, 4))
    if not np.allclose(inverse[:, :3, :3], np.eye(3)):
        raise ValueError("Citizen bind axes changed")
    pivots = {nodes[i]["name"]: ue(-m[3, :3]) * 100 for i, m in zip(joints, inverse)}
    lookup = {node["name"]: i for i, node in enumerate(nodes)}

    def tree(index):
        yield index
        for child in nodes[index].get("children", []):
            yield from tree(child)

    meshes = {}
    for primitive in doc["meshes"][0]["primitives"]:
        a = primitive["attributes"]
        surface = doc["materials"][primitive["material"]]["name"].removeprefix("M_Character")
        meshes[surface] = (
            ue(read(a["POSITION"])) * 100, ue(read(a["NORMAL"])), read(a["TEXCOORD_0"]),
            read(a["JOINTS_0"]), read(a["WEIGHTS_0"]), read(primitive["indices"]).reshape(-1, 3)
        )

    for root, tip in PARTS:
        origin = pivots[root]
        x = unit(pivots[tip] - origin) if tip else np.array([0., 0., 1.])
        y = unit(np.cross([1., 0., 0.], x))
        frame = np.column_stack([x, y, np.cross(x, y)])
        descendants = np.isin(joints, list(tree(lookup[root])))
        for surface in SECTIONS:
            p, n, tex, ids, weights, triangles = meshes[surface]
            verts = np.column_stack(((p - origin) @ frame, n @ frame, tex))
            influence = (weights * descendants[ids]).sum(axis=1)
            # A 50% majority alone removes the hip seam from loose garments.
            # Admit blended vertices around the joint, then cut each crossing
            # triangle exactly at the pivot. The weight test avoids including
            # any other skeleton branch on the far side of the same plane.
            eligible = influence >= .20
            if root.startswith("upperleg"):
                eligible &= p[:, 1] * origin[1] > 0
            radius = 6.9 if not tip else 6.4 if tip.startswith("wrist") else 9.8
            yield root, surface, *clip(verts, triangles, eligible, radius, surface)


def fit_seam(vertices, faces, radius, surface):
    """Close the saddle at the shoulder and hip where garments span the joint.

    Weight boundaries can turn inward before reaching the origin plane.
    Only pull the open edge connected to that plane down onto the cut.
    Weld by position for finding the boundary, retaining separate UV islands.
    """
    p = vertices[:, :3]
    points, inverse = np.unique(np.round(p, 4), axis=0, return_inverse=True)
    ids = inverse.ravel()[faces]
    edges = np.vstack([ids[:, [0, 1]], ids[:, [1, 2]], ids[:, [2, 0]]])
    edges, counts = np.unique(np.sort(edges, axis=1), axis=0, return_counts=True)
    border = edges[counts == 1]
    seam = points[:, 0] == 0.
    if not seam.any():
        return
    if surface == "Cloth" and radius != 6.9:
        while True:
            linked = border[seam[border].any(axis=1)].ravel()
            new = linked[(~seam[linked]) & (points[linked, 0] < 19.)]
            if not new.size:
                break
            seam[new] = True
    p[seam[inverse.ravel()], 0] = 0.
    # The first five centimetres transition from the cap rim back to the
    # original garment. Distal geometry, UVs and authored normals stay intact.
    blend = np.clip(1. - p[:, 0] / 5., 0., 1.)
    current = np.maximum(1.e-5, np.linalg.norm(p[:, 1:], axis=1))
    target = radius * (.98 if surface == "Cloth" else .94)
    p[:, 1:] *= (1. + blend * (target / current - 1.))[:, None]


def clip(vertices, triangles, eligible, radius, surface):
    x = vertices[:, 0]
    keep = eligible & (x >= 0)
    inside = keep[triangles]
    faces = triangles[inside.all(axis=1)].tolist()
    partial = triangles[inside.any(axis=1) & ~inside.all(axis=1)]
    intersections = {}
    generated = []

    def cut(i, j):
        # Share edge intersections only when both indices agree. Coincident
        # vertices at UV seams must retain their separate texture coordinates.
        key = (min(i, j), max(i, j))
        if key not in intersections:
            if x[i] >= 0 and x[j] >= 0:
                return i if keep[i] else j
            fraction = x[i] / (x[i] - x[j])
            v = vertices[i] + fraction * (vertices[j] - vertices[i])
            v[0] = 0.
            intersections[key] = len(vertices) + len(generated)
            generated.append(v)
        return intersections[key]

    for face in partial.tolist():
        polygon = []
        for i, j in zip(face, face[1:] + face[:1]):
            if keep[i]:
                polygon.append(i)
            if keep[i] != keep[j]:
                polygon.append(cut(i, j))
        for k in range(1, len(polygon) - 1):
            faces.append([polygon[0], polygon[k], polygon[k + 1]])

    if not faces:
        return np.empty((0, 8), "<f4"), np.empty((0, 3), "<i4")
    if generated:
        vertices = np.vstack((vertices, generated))
    faces = np.array(faces)
    faces = faces[(faces != np.roll(faces, 1, axis=1)).all(axis=1)]
    if surface in ("Cloth", "Skin"):
        used, remap = np.unique(faces.ravel(), return_inverse=True)
        faces = remap.reshape(-1, 3)
        vertices = vertices[used].copy()
        fit_seam(vertices, faces, radius, surface)
    positions = vertices[faces, :3]
    normal = np.cross(positions[:, 1] - positions[:, 0], positions[:, 2] - positions[:, 0])
    good = np.linalg.norm(normal, axis=1) > 1.e-6
    faces, normal = faces[good], normal[good]
    # glTF to actor coordinates reflects handedness. Most triangles already
    # have Unreal's clockwise front face. Check against authored smooth normals
    # after slicing, including the tiny folded faces on clothes and hair.
    wrong = (normal * vertices[faces, 3:6].sum(axis=1)).sum(axis=1) > 0
    faces[wrong] = faces[wrong][:, [0, 2, 1]]
    used, remap = np.unique(faces.ravel(), return_inverse=True)
    packed = vertices[used].copy()
    norms = np.linalg.norm(packed[:, 3:6], axis=1)
    if not np.isfinite(packed).all() or (norms < 1.e-8).any():
        raise ValueError("Non-finite data or undefined surface normal")
    packed[:, 3:6] /= norms[:, None]
    packed = packed.astype("<f4")
    indices = remap.reshape(-1, 3).astype("<i4")
    # Check after conversion because the engine consumes single-precision
    # coordinates and nearby cut points can collapse when rounded.
    p = packed[indices, :3]
    normals = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
    if ((normals * packed[indices, 3:6].sum(axis=1)).sum(axis=1) >= 0).any():
        raise ValueError(f"Degenerate or inward-facing {surface} triangle")
    return packed, indices


def bake():
    payload = bytearray(struct.pack("<i", 0x31465254))
    for variant in MODELS:
        piece = []
        for root, surface, vertices, triangles in model(variant):
            payload.extend(struct.pack("<ii", len(vertices), triangles.size))
            payload.extend(vertices.tobytes())
            payload.extend(triangles.tobytes())
            piece.append(vertices)
            if surface == SECTIONS[-1]:
                points = np.vstack(piece)[:, :3]
                seam = points[points[:, 0] == 0.]
                if len(seam) < 3 or points[:, 0].min() < 0:
                    raise ValueError(f"Missing section at {variant}/{root} pivot")
                angles = np.sort(np.arctan2(seam[:, 1], seam[:, 2]))
                if np.max(np.diff(np.r_[angles, angles[0] + 2 * np.pi])) > np.pi / 4:
                    raise ValueError(f"Open seam at {variant}/{root} pivot")
                radius = np.linalg.norm(seam[:, 1:], axis=1).max()
                print(f"{variant:6} {root:13} {len(points):6} vertices  "
                      f"length {points[:, 0].max():5.1f} cm  seam radius {radius:4.1f} cm")
                piece.clear()
    return payload


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Compare against the staged content without writing")
    args = parser.parse_args()
    data = bake()
    if args.check:
        if TARGET.read_bytes() != data:
            raise SystemExit("Rebake trauma_fragments.bin to match the current character geometry")
    else:
        TARGET.write_bytes(data)
    print(f"{len(data)} bytes  SHA256 {hashlib.sha256(data).hexdigest()}")
