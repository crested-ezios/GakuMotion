"""Export local structurally compatible skinned meshes, without motion data."""

import argparse
from hashlib import sha256
from pathlib import Path
import struct

import numpy as np
import UnityPy
from UnityPy.helpers.MeshHelper import MeshHandler

from export_asset import array, sized_string


MAGIC = b"GKMESH01"
CHANNELS = [(0, 3), (0, 3), (0, 4), (2, 4), (1, 2), (1, 2)] + [(0, 0)] * 6 + [(0, 4), (10, 4)]
ARM_ROLES = ("Arm", "ForeArm", "Hand", "ForeArm_H")


def palette(renderer):
    return [bone.read().m_GameObject.read().m_Name for bone in renderer.m_Bones]


def load_candidates(source):
    UnityPy.config.FALLBACK_UNITY_VERSION = "6000.0.77f1"
    collection = UnityPy.load(str(source))
    for obj in collection.objects:
        if obj.type.name != "SkinnedMeshRenderer":
            continue
        renderer = obj.read()
        names = set(palette(renderer))
        if any(all(side + role in names for role in ARM_ROLES) for side in ("Left", "Right")):
            mesh = renderer.m_Mesh.read()
            if mesh:
                yield renderer, mesh


def profile_payload(renderer, mesh):
    names = palette(renderer)
    count = mesh.m_VertexData.m_VertexCount
    bones = len(names)
    shapes = mesh.m_Shapes
    if (not 0 < count <= 225_000 or not 0 < bones <= 1024 or len(set(names)) != bones or
            any(not 0 < len(name) <= 128 or not all(32 <= ord(c) < 127 for c in name) for name in names) or
            any((shapes.channels, shapes.fullWeights, shapes.shapes, shapes.vertices)) or
            [(c.format, c.dimension) for c in mesh.m_VertexData.m_Channels] != CHANNELS):
        raise ValueError("Unsupported vertex streams, blend shapes, or ordered bone palette")
    index_format = mesh.m_IndexFormat
    if index_format not in (0, 1):
        raise ValueError("Unsupported mesh index format")
    stride = (2, 4)[index_format]
    counts = []
    index_count = 0
    if not 0 < len(mesh.m_SubMeshes) <= 32:
        raise ValueError("Unsupported submesh count")
    for submesh in mesh.m_SubMeshes:
        size = submesh.indexCount
        if (submesh.topology != 0 or submesh.baseVertex != 0 or size <= 0 or size % 3 or
                submesh.firstByte != index_count * stride):
            raise ValueError("Expected ordered triangle submeshes with base vertex zero")
        counts.append(size)
        index_count += size
    if index_count > 1_500_000:
        raise ValueError("Index data exceeds the geometry profile limit")
    source = MeshHandler(mesh)
    source.process()
    positions = array(source.m_Vertices, (count, 3), "<f4", "positions")
    normals = array(source.m_Normals, (count, 3), "<f4", "normals")
    tangents = array(source.m_Tangents, (count, 4), "<f4", "tangents")
    colors = array(source.m_Colors, (count, 4), "u1", "colors")
    uv0 = array(source.m_UV0, (count, 2), "<f4", "UV0")
    uv1 = array(source.m_UV1, (count, 2), "<f4", "UV1")
    indices = array(source.m_IndexBuffer[:index_count], (index_count,), "<u4", "ordered indices")
    slots = array(source.m_BoneIndices, (count, 4), "<u4", "palette indices")
    weights = array(source.m_BoneWeights, (count, 4), "<f4", "weights")
    binds = array([[[getattr(m, f"e{r}{c}") for c in range(4)] for r in range(4)]
                   for m in mesh.m_BindPose], (bones, 4, 4), "<f4", "inverse binds")
    if (np.max(indices) >= (min(count, 65536) if index_format == 0 else count) or
            np.max(slots) >= bones or np.any(weights < 0) or np.any(weights > 1) or
            np.max(np.abs(weights.sum(axis=1)-1.)) > 1.e-5 or
            not np.allclose(binds[:, 3, :], [0., 0., 0., 1.], atol=1.e-5, rtol=0) or
            np.any(np.abs(np.linalg.det(binds[:, :3, :3])) < 1.e-8)):
        raise ValueError("Out-of-range indices or invalid weights or inverse binds")
    if any(not np.array_equal(uv, uv.astype("<f2").astype("<f4")) for uv in (uv0, uv1)):
        raise ValueError("UV data differs from the supported half-precision source stream")
    payload = bytearray(struct.pack("<5I", count, bones, index_count, len(counts), index_format))
    for values in (np.asarray(counts, dtype="<u4"), positions, normals, tangents, uv0, uv1,
                   colors, indices, slots, weights, binds):
        payload.extend(values.tobytes())
    for name in names:
        payload.extend(sized_string(name))
    if len(payload) + 44 > 32 * 1024 * 1024:
        raise ValueError("Geometry profile exceeds the file size limit")
    return bytes(payload)


def export_file(source, output):
    success = 0
    for renderer, mesh in load_candidates(source):
        try:
            payload = profile_payload(renderer, mesh)
        except ValueError as error:
            print(f"{source.name}: skipped incompatible geometry ({error})")
            continue
        digest = sha256(payload)
        name = output / f"{digest.hexdigest()}.gkmesh"
        name.write_bytes(MAGIC + struct.pack("<I", len(payload)) + digest.digest() + payload)
        print(f"{name.name}  {mesh.m_VertexData.m_VertexCount} vertices  "
              f"{len(mesh.m_SubMeshes)} submeshes  {len(renderer.m_Bones)} bones")
        success += 1
    return success


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, nargs="+", required=True,
                        help="Local asset archive or local directory of .unity3d files")
    parser.add_argument("--out", type=Path, required=True, help="Local cache directory for .gkmesh files")
    args = parser.parse_args()
    files = [file for path in args.source
             for file in (sorted(path.glob("*.unity3d")) if path.is_dir() else [path])]
    args.out.mkdir(parents=True, exist_ok=True)
    if sum(export_file(file, args.out) for file in files) == 0:
        parser.error("No compatible skinned mesh was exported")


if __name__ == "__main__":
    main()
