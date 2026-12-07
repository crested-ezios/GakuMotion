"""Export the archived pink jacket and sampled source twist curves for the local trial."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

import numpy as np
import UnityPy
from UnityPy.helpers.MeshHelper import MeshHandler

SOURCE_SHA = "115208b53729da558ab077085f22d7d21acda3aea04525a232bdd49257afabb9"
WEIGHT_SHA = "b28ad18001360d47b156dfebe8eb53f8622a8d3177a0b47812f5e7e03fca9c79"
MAGIC = b"GKSLV001"


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def load_pack(path):
    with np.load(path, allow_pickle=False) as pack:
        return dict(pack)


def array(value, shape, dtype, label):
    a = np.asarray(value, dtype=dtype)
    if a.shape != shape or not np.isfinite(a).all():
        raise ValueError(f"{label}: expected finite array {shape}, saw {a.shape}")
    return a


def vec3(v):
    return v.x, v.y, v.z


def sized_string(s):
    raw = s.encode("ascii")
    return struct.pack("<I", len(raw)) + raw


def content(source, motions, probe_dir):
    sleeve_dir = probe_dir / "saki-elbow-reweight"
    source_hash = digest(source)
    if source_hash != SOURCE_SHA:
        raise ValueError("The source archive differs from the verified pink uniform")
    UnityPy.config.FALLBACK_UNITY_VERSION = "6000.0.77f1"
    bundle = UnityPy.load(source.read_bytes())
    matching = [obj.read() for obj in bundle.objects
                if obj.type.name == "Mesh" and obj.peek_name() == "Geo_Body"]
    if len(matching) != 1:
        raise ValueError("Expected one exact Geo_Body mesh in the source archive")
    mesh = matching[0]
    topology = mesh.m_SubMeshes
    shapes = mesh.m_Shapes
    channels = mesh.m_VertexData.m_Channels
    # Verify every position, shading, texture and skin stream that would be needed
    # to reconstruct the non-readable runtime mesh. UV0/UV1 are stored as half.
    expected_channels = [(0,3),(0,3),(0,4),(2,4),(1,2),(1,2)] + [(0,0)]*6 + [(0,4),(10,4)]
    if (mesh.m_IsReadable or len(topology) != 1 or
        any((shapes.channels, shapes.fullWeights, shapes.shapes, shapes.vertices)) or
        [(c.format,c.dimension) for c in channels] != expected_channels):
        raise ValueError("Unsupported mesh stream, blend shapes or readability differs from the trial asset")
    submesh = topology[0]
    v, nf, n, virtual = 17135, 74412, 110, 21
    if (submesh.topology, submesh.indexCount, submesh.baseVertex, submesh.firstByte,
        submesh.firstVertex, submesh.vertexCount, mesh.m_IndexFormat) != (0,nf,0,0,0,v,0):
        raise ValueError("Source mesh topology or index format differs from the verified archive")
    handler = MeshHandler(mesh)
    handler.process()
    positions = array(handler.m_Vertices, (v,3), "<f4", "positions")
    normals = array(handler.m_Normals, (v,3), "<f4", "normals")
    tangents = array(handler.m_Tangents, (v,4), "<f4", "tangents")
    colors = array(handler.m_Colors, (v,4), "u1", "colors")
    uv0 = array(handler.m_UV0, (v,2), "<f4", "uv0")
    uv1 = array(handler.m_UV1, (v,2), "<f4", "uv1")
    original_slots = array(handler.m_BoneIndices, (v,4), "<u4", "original influence indices")
    weights = array(handler.m_BoneWeights, (v,4), "<f4", "influence weights")
    indices = array(handler.m_IndexBuffer, (nf,), "<u4", "index order")
    binds = array([[[getattr(m, f"e{row}{col}") for col in range(4)] for row in range(4)]
                   for m in mesh.m_BindPose], (n,4,4), "<f4", "inverse bind matrices")
    if np.max(indices) >= v or np.max(original_slots) >= n or np.max(np.abs(np.sum(weights, axis=1)-1.)) > 1.e-6:
        raise ValueError("Invalid triangle index, influence index or total skin weight")
    if any(not np.array_equal(u, u.astype("<f2").astype("<f4")) for u in (uv0, uv1)):
        raise ValueError("Expected exactly representable source half values in secondary UV data")

    original = load_pack(sleeve_dir / "blender-comparison" / "engine" / "input.npz")
    hybrid = load_pack(sleeve_dir / "hybrid-volume" / "native" / "input.npz")
    candidate = sleeve_dir / "alternate" / "edge-3-skin-candidate.npz"
    edge_hash = digest(candidate)
    if edge_hash != WEIGHT_SHA:
        raise ValueError("The four-slot edge-3 candidate differs from the verified revision")
    edge = load_pack(candidate)
    names = original["names"].tolist()
    if len(names)!=n or len(set(names))!=n or names!=hybrid["names"][:n].tolist():
        raise ValueError("Original palette disagrees with edge-3")
    for field, raw in (("vertices",positions),("uv",uv0),("bind",binds),("slots",original_slots),("weights",weights)):
        if not np.array_equal(original[field], raw):
            raise ValueError(f"{field} disagrees with native fixture")
    by_mesh = indices.reshape(-1,3)
    confirmed = np.array(sorted(map(tuple,by_mesh)),dtype="<u4")
    if not np.array_equal(original["triangles"], confirmed) or not np.array_equal(hybrid["triangles"], confirmed):
        raise ValueError("Archive and fixture oriented face sets differ")
    edge_slots = array(hybrid["slots"], (v,4), "<u4", "edge-3 indices")
    edge_mask = original_slots != edge_slots
    source_idx = np.asarray(edge["vertexIds"],dtype=int)
    if (not np.array_equal(edge_slots[source_idx], edge["slots"]) or
        not np.array_equal(weights[source_idx], edge["weights"]) or
        np.count_nonzero(np.any(edge_mask & (weights > 0), axis=1)) != 22):
        raise ValueError("Edge-3 influence changes disagree with the verified candidate")
    recipes = array(edge["virtual"], (virtual,3), "<f4", "edge-3 recipes")
    virtual_donors = recipes[:,0].astype("<u4")
    expected_binds = np.concatenate((binds, binds[virtual_donors]))
    if not np.array_equal(hybrid["bind"], expected_binds):
        raise ValueError("Edge-3 virtual bind matrices differ from their original donor")
    if np.max(edge_slots) >= n+virtual:
        raise ValueError("Edge-3 palette index exceeds original and virtual bones")
    original_of_slot = np.concatenate((np.arange(n,dtype="<u4"), virtual_donors))
    if not np.array_equal(original_of_slot[edge_slots[weights>0]],original_slots[weights>0]):
        raise ValueError("Edge-3 changed an original donor instead of distributing its own twist")
    forearm = [names.index(s) for s in ("LeftForeArm_H", "RightForeArm_H")]
    if any(np.any(((original_slots==i) != (edge_slots==i)) & (weights>0)) for i in forearm):
        raise ValueError("Cannot change ForeArm_H influence entries")

    masks = [array(original[key], (v,), "<f4", key) for key in ("dq_mask","smooth_mask")]
    if not all(np.array_equal(hybrid[key], original[key]) for key in ("dq_mask","smooth_mask")):
        raise ValueError("Hybrid trial mask changed")
    anchors = np.asarray(hybrid["anchors"],dtype=int)
    if np.any(masks[1][anchors] != 0) or len(anchors) != 6:
        raise ValueError("Fully ForeArm_H-bound vertices must be pinned in the smooth mask")
    old_weld = array(original["weld"], (v,), "<u4", "original equal-weight weld")
    new_weld = array(hybrid["weld"], (v,), "<u4", "edge-3 equal-weight weld")
    old_reps = np.asarray(original["representatives"],dtype="<u4")
    new_reps = np.asarray(hybrid["representatives"],dtype="<u4")
    for weld, reps in ((old_weld,old_reps),(new_weld,new_reps)):
        if np.any(reps >= v) or np.any(weld >= len(reps)) or not np.array_equal(weld[reps],np.arange(len(reps))):
            raise ValueError("Invalid equal-weight weld representatives")
    topology_hash = sha256(b"gkm-topology-v1\0"+struct.pack("<5I",v,1,0,0,nf)+indices.tobytes()).hexdigest()
    zeros_canonical = positions.copy()
    zeros_canonical[zeros_canonical == 0] = 0
    rest_hash = sha256(b"gkm-rest-order-v1\0"+struct.pack("<I",v)+zeros_canonical.tobytes()).hexdigest()
    prior_tracks = json.loads((probe_dir / "segmented-twist" / "channel-proof.json").read_bytes())["songs"]

    bounds = (*vec3(mesh.m_LocalAABB.m_Center),*vec3(mesh.m_LocalAABB.m_Extent))
    # Packing version defines exact order and flattening by row rather than native ABI layout.
    payload = bytearray(struct.pack("<7I",v,nf,n,virtual,len(old_reps),len(new_reps),len(prior_tracks)))
    for s in ("hski-schl-0000","mdl_chr_hski-schl-0000_body","Geo_Body",source_hash,edge_hash,topology_hash,rest_hash):
        payload += sized_string(s)
    payload += struct.pack("<8f",*bounds,float(edge["response"]),float(edge["opposingGate"]))
    for values in (positions,normals,tangents,uv0,uv1,colors,indices,original_slots,edge_slots,weights,binds,
                   old_weld,old_reps,new_weld,new_reps,*masks):
        payload += values.tobytes()
    for name in names:
        payload += sized_string(name)
    for donor, axis, station in recipes:
        payload += struct.pack("<IIf",int(donor),int(axis),station)

    motion_meta = {}
    for title,stem in (("Getcha!","getcha"),("Whiplash","whiplash")):
        clip = motions / title / "motion.gkclip"
        vmd = motions / title / "source.vmd"
        published = prior_tracks[title]
        clip_hash,vmd_hash = digest(clip),digest(vmd)
        if clip_hash != published["clipSha256"] or vmd_hash != published["sourceSha256"]:
            raise ValueError(f"Playback and captured source phase tracks disagree for {title}")
        curves = load_pack(probe_dir / "segmented-twist" / f"{stem}-rolls.npz")["Right_raw"]
        timeline = array(curves, (len(curves),2), "<f4", f"{title} upper/lower phase")
        payload += sized_string(title) + sized_string(clip_hash) + sized_string(vmd_hash)
        payload += struct.pack("<fI",30.,len(curves)) + timeline.tobytes()
        motion_meta[title] = dict(clipSha256=clip_hash, sourceSha256=vmd_hash, frames=len(curves), sourceFps=30)

    blob = MAGIC+struct.pack("<I",len(payload))+sha256(payload).digest()+payload
    return blob, dict(vertexCount=v,indexCount=nf,bindCount=n,virtualCount=virtual,
                      sourceAssetSha256=source_hash,edge3Sha256=edge_hash,sourceIsReadable=mesh.m_IsReadable,
                      topologySha256=topology_hash,restOrderSha256=rest_hash,
                      boundsCenter=bounds[:3],boundsExtent=bounds[3:],channels=expected_channels,blendShapeCount=0,
                      payloadSha256=sha256(payload).hexdigest(),fileSha256=sha256(blob).hexdigest(),motions=motion_meta)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--asset", type=Path, required=True, help="Archived pink uniform body bundle")
    parser.add_argument("--motions", type=Path, required=True, help="Motion library with the verified source clips")
    parser.add_argument("--probe-dir", type=Path, required=True, help="Directory containing the captured sleeve and twist fixtures")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    blob, provenance = content(args.asset, args.motions, args.probe_dir)
    args.out.parent.mkdir(parents=True,exist_ok=True)
    args.out.write_bytes(blob)
    args.out.with_suffix(".json").write_text(json.dumps(provenance, indent=2)+"\n",encoding="utf-8")
    print(args.out)
    print(provenance["fileSha256"])


if __name__ == "__main__":
    main()
