"""Check and project a single opt-in BakeMesh sleeve ROI receipt offline."""
import argparse
import json
import math
from pathlib import Path

from validate_receipt import PHASE, READS, ROLES, RUNTIME_CONTRACT, STAMP
from validate_receipt import dot, int_at, matrix, need, point, scalar, vector


CAMERA_SCOPE = "actor_tick_main_camera_observation"
STAMP_FIELDS = (
    *STAMP, "actorInstanceId", "playerEvaluationSerial", "sourceFrame", "sourceFps",
    "sourceTime", "samplePositionFrames", "frame0", "frame1", "alpha",
)


def check_same_observed_tick(receipt, side, frame):
    aux, proof = receipt["aux"], receipt["proof"]
    mesh = aux["wristMesh"]
    _, forearm, hand = ROLES[side]
    need(receipt.get("receiptVersion") == 1 and proof.get("runtimeContract") == RUNTIME_CONTRACT,
         "unsupported wrist capture contract")
    need(mesh["phase"] == PHASE and mesh["status"] in ("sampled", "sampled_partial_budget"),
         "no successful BakeMesh observation")
    need((mesh["side"], mesh["forearmHid"], mesh["handHid"]) == (side, forearm, hand),
         "capture side or Humanoid channel mismatch")
    surface = mesh["surface"]
    need(surface.get("kind") == "baked_scratch_elbow_roi", "unexpected surface source")
    stamps = [proof["reads"][stage] for stage in READS] + [surface["surfaceEnd"]]
    first = stamps[0]
    for key in STAMP_FIELDS:
        value = first.get(key)
        need(scalar(value) and all(stamp.get(key) == value for stamp in stamps),
             f"absent or changed observed tick field {key}")
    for key in STAMP:
        need(int_at(first[key]) and first[key] == aux[key], f"capture {key} mismatch")
    need(int_at(first["playerEvaluationSerial"], 1) and first["actorInstanceId"] != 0, "invalid tick identity")
    fps = first["sourceFps"]
    need(first["sourceFrame"] == proof["sourceFrame"] == frame and fps > 0 and fps == proof["sourceFps"],
         "unexpected source frame or frame rate")
    need(int_at(first["frame0"]) and first["frame1"] in (first["frame0"], first["frame0"] + 1) and
         0 <= first["alpha"] < 1 and (first["frame0"] != first["frame1"] or first["alpha"] == 0),
         "invalid sampler bracket")
    need(max(abs(first["samplePositionFrames"] - frame),
             abs(first["sourceTime"] * fps - frame),
             abs(first["frame0"] + first["alpha"] - first["samplePositionFrames"])) <= 0.002,
         "unexpected sampler position")

    renderer_to_world = matrix(mesh["rendererLocalToWorld"], "rendererLocalToWorld")
    before, after = proof["bindingBefore"], proof["bindingAfter"]
    for key in ("renderer", "mesh", "vertexCount"):
        need(before[key] == after[key] == mesh[key], f"BakeMesh binding {key} changed")
    for key in ("rendererToken", "sharedMeshToken"):
        need(isinstance(before.get(key), str) and before[key] and before[key] == after.get(key),
             f"BakeMesh binding {key} absent or changed")
    for key in ("character", "costumeAssetId", "topologySha256", "restOrderSha256"):
        need(before.get(key) == after.get(key), f"BakeMesh binding {key} changed")
    for binding in (before, after):
        bound = matrix(binding["rendererLocalToWorld"], "bound rendererLocalToWorld")
        need(max(abs(a - b) for a, b in zip(bound, renderer_to_world)) <= 2e-5,
             "renderer transform changed across BakeMesh")
    return mesh, surface, renderer_to_world


def indexed_points(channel, limit, max_points):
    rows = channel["points"]
    need(isinstance(rows, list) and len(rows) <= max_points and len(rows) == channel["emittedCount"],
         "point array count mismatch")
    result = {}
    for row in rows:
        index = row["index"]
        need(int_at(index) and index < limit and index not in result, "invalid or repeated surface index")
        result[index] = vector(row["rendererLocal"], 3, "surface vector")
    return result


def world_points(mesh, surface, renderer_to_world):
    vertices = surface["vertices"]
    total = vertices["sourceCount"]
    need(int_at(total, 1) and total <= 24_000 and total == mesh["vertexCount"], "unexpected scratch vertex count")
    positions = indexed_points(vertices, total, 512)
    inside, inspected = vertices["insideRoi"], vertices["inspected"]
    need(int_at(inside) and int_at(inspected) and len(positions) <= inside <= inspected <= total,
         "inconsistent vertex scan counts")
    complete = vertices["status"] == "complete"
    if complete:
        need(inspected == total and len(positions) == inside, "incomplete position scan reported as complete")
    world = {i: point(renderer_to_world, xyz) for i, xyz in positions.items()}
    elbow = vector(mesh["elbowWorld"], 3, "elbowWorld")
    wrist = vector(mesh["wristWorld"], 3, "wristWorld")
    axis = tuple(b - a for a, b in zip(elbow, wrist))
    length = math.sqrt(dot(axis, axis))
    need(0.01999 <= length <= 1.00001, "bad elbow-to-wrist basis")
    roi = surface["roi"]
    low, high, radius = (roi[key] for key in ("axisMinInclusive", "axisMaxExclusive", "radiusMaxMeters"))
    need(all(scalar(x) for x in (low, high, radius)) and
         max(abs(a - b) for a, b in zip((low, high, radius), (-0.36, 0.36, 0.09))) <= 1e-6,
         "unsupported sleeve ROI")
    for xyz in world.values():
        offset = tuple(a - b for a, b in zip(xyz, elbow))
        t = dot(offset, axis) / (length * length)
        residual = math.dist(offset, tuple(t * v for v in axis))
        need(low - 1e-4 <= t <= high + 1e-4 and residual <= radius + 2e-5, "point outside reported sleeve ROI")
    return world, complete


def inspect_optional(surface, world):
    normals, triangles = surface["normals"], surface["triangles"]
    vertices = surface["vertices"]
    directions = indexed_points(normals, vertices["sourceCount"], 512)
    need(directions.keys() <= world.keys(), "normal without a captured position")
    normal_complete = normals["status"] == "complete"
    if normal_complete:
        need(normals["sourceCount"] == vertices["sourceCount"] and directions.keys() == world.keys(),
             "incomplete normal channel reported as complete")
    nonzero_normals = bool(directions) and all(dot(v, v) > 1e-12 for v in directions.values())
    faces = triangles["faces"]
    need(isinstance(faces, list) and len(faces) <= 1024 and len(faces) == triangles["emittedCount"],
         "face array count mismatch")
    submeshes = triangles["submeshCount"]
    need(not faces or (int_at(submeshes, 1) and submeshes <= 64), "bad scratch submesh count")
    usable_faces = 0
    for face in faces:
        indices, slot = face["indices"], face["submesh"]
        need(isinstance(indices, list) and len(indices) == 3 and
             all(int_at(i) and i in world for i in indices) and int_at(slot) and slot < submeshes,
             "face refers to an uncaptured vertex or submesh")
        a, b, c = (world[i] for i in indices)
        ab = tuple(y-x for x, y in zip(a, b))
        ac = tuple(y-x for x, y in zip(a, c))
        cross = tuple(ab[(k+1) % 3] * ac[(k+2) % 3] - ab[(k+2) % 3] * ac[(k+1) % 3] for k in range(3))
        usable_faces += dot(cross, cross) > 1e-20
    triangle_complete = triangles["status"] == "complete"
    if triangle_complete:
        source, inspected = triangles["sourceIndexCount"], triangles["inspectedIndices"]
        need(triangles["sourceIndexCountComplete"] is True and int_at(source, 3) and
             source <= 180_000 and source % 3 == 0 and source == inspected and len(faces) == triangles["insideRoi"],
             "incomplete triangle channel reported as complete")
    return normal_complete and nonzero_normals, triangle_complete and bool(usable_faces), usable_faces


def project_camera(surface, world):
    before, after = (surface[stage] for stage in ("cameraBefore", "cameraAfter"))
    need(all(camera.get("scope") == CAMERA_SCOPE for camera in (before, after)), "unexpected camera scope")
    if not all(camera.get("status") == "observed" for camera in (before, after)):
        return {"status": "unavailable", "screenPoints": [],
                "readStatuses": [before.get("status"), after.get("status")]}
    token = before.get("instanceToken")
    need(isinstance(token, str) and token and token == after.get("instanceToken"), "camera changed across BakeMesh")
    width, height = (before[key] for key in ("pixelWidth", "pixelHeight"))
    need(int_at(width, 1) and int_at(height, 1) and
         (width, height) == (after["pixelWidth"], after["pixelHeight"]), "invalid or changed camera viewport")
    view = matrix(before["worldToCamera"], "camera worldToCamera")
    projection = vector(before["projection"], 16, "camera projection")
    need(any(projection[12:]), "invalid projection homogeneous row")
    for key, current in (("worldToCamera", view), ("projection", projection)):
        other = vector(after[key], 16, f"second camera {key}")
        need(max(abs(a-b) for a, b in zip(current, other)) <= 1e-5, f"camera {key} changed across BakeMesh")
    screen = []
    for index, xyz in world.items():
        camera = point(view, xyz)
        clip = [dot(projection[i:i+4], (*camera, 1)) for i in range(0, 16, 4)]
        if clip[3] <= 1e-8 or not all(map(math.isfinite, clip)):
            continue
        nx, ny, nz = (value / clip[3] for value in clip[:3])
        if max(abs(nx), abs(ny), abs(nz)) <= 1:
            screen.append({"index": index, "viewportPixelsBottomLeft": [(nx+1) * width/2, (ny+1) * height/2]})
    return {"status": "actor_tick_viewport_only", "sizePixels": [width, height], "screenPoints": screen,
            "outsideFrustumOrBehind": len(world) - len(screen)}


def validate(receipt, side, frame):
    mesh, surface, renderer_to_world = check_same_observed_tick(receipt, side, frame)
    world, positions_complete = world_points(mesh, surface, renderer_to_world)
    normals_complete, triangles_complete, usable_faces = inspect_optional(surface, world)
    camera = project_camera(surface, world)
    return {
        "status": "observed_scratch_scope_only",
        "side": side, "sourceFrame": frame, "sampledVertices": len(world), "nondegenerateFaces": usable_faces,
        "positionsCompleteInRoi": positions_complete and bool(world),
        "localSurfaceWithNormalsAvailable": positions_complete and normals_complete and triangles_complete,
        "channelStatuses": {name: surface[name]["status"] for name in ("vertices", "normals", "triangles")},
        "identityUnknowns": [key for key in ("costumeAssetId", "topologySha256", "restOrderSha256")
                             if not receipt["proof"]["bindingAfter"].get(key)],
        "nativeEvaluatorIdObserved": all(
            receipt["proof"]["reads"][stage].get("unityEvaluationId") is not None for stage in READS
        ) and surface["surfaceEnd"].get("unityEvaluationId") is not None,
        "screenshotProjectionVerified": False,
        "camera": camera,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("receipt", type=Path)
    parser.add_argument("--side", choices=ROLES, required=True)
    parser.add_argument("--frame", type=int, required=True)
    args = parser.parse_args()
    try:
        result = validate(json.loads(args.receipt.read_text(encoding="utf-8-sig")), args.side, args.frame)
    except (KeyError, TypeError, ValueError, OSError) as error:
        parser.exit(2, f"surface receipt rejected: {error}\n")
    print(json.dumps(result, indent=2, allow_nan=False))


if __name__ == "__main__":
    main()