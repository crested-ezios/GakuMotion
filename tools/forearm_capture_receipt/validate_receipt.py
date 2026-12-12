"""Offline gate for a one-sided arm pose and BakeMesh handoff receipt."""
import argparse
import json
import math
from pathlib import Path
import re
import sys

POSITION_TOLERANCE_M = 2e-5
BONE_TOLERANCE = 1e-2
PHASE = "after_motion_and_secondary_callbacks"
RUNTIME_CONTRACT = "gakumotion-wrist-capture/v1"
READS = ("pose", "bakeBefore", "bakeAfter")
SAMPLE_TOLERANCE_FRAMES = 0.002
STAMP = ("probeId", "unityFrame", "poseSerial", "actorToken", "actorEpoch", "motionGeneration")
BINDING = ("character", "costumeAssetId", "renderer", "mesh", "vertexCount",
           "topologySha256", "restOrderSha256")
ROLES = {"left": ("Left", 15, 17), "right": ("Right", 16, 18)}


def need(condition, message):
    if not condition:
        raise ValueError(message)


def int_at(value, minimum=0):
    return type(value) is int and value >= minimum


def scalar(value):
    return type(value) in (float, int) and math.isfinite(value)


def vector(value, length, name):
    need(isinstance(value, list) and len(value) == length and all(map(scalar, value)),
         f"{name} must be a finite {length}-vector")
    return value


def delta(a, b):
    return tuple(x - y for x, y in zip(a, b))


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def point(matrix, xyz):
    return tuple(dot(matrix[i:i+4], (*xyz, 1)) for i in (0, 4, 8))


def matrix(value, name):
    m = vector(value, 16, name)
    need(math.dist(m[12:], [0, 0, 0, 1]) <= 1e-6, f"{name}: expected row-major affine matrix")
    determinant = (m[0] * (m[5]*m[10] - m[6]*m[9])
                   - m[1] * (m[4]*m[10] - m[6]*m[8])
                   + m[2] * (m[4]*m[9] - m[5]*m[8]))
    need(abs(determinant) > 1e-8, f"{name}: singular linear transform")
    return m


def consistent_positions(a, b):
    return math.dist(a, b) <= POSITION_TOLERANCE_M


def digest(value):
    return isinstance(value, str) and re.fullmatch(r"[0-9a-f]{64}", value) is not None


def clock_close(value, expected):
    return scalar(value) and scalar(expected) and abs(value-expected) <= 0.002


def check_instrumented_proof(proof):
    need(proof.get("runtimeContract") == RUNTIME_CONTRACT,
         "missing or unsupported instrumented runtimeContract")
    need(proof.get("readStatus") == "observed",
         "instrumented receipt is provisional or missing observed readStatus")
    unknown = proof.get("unknown")
    need(isinstance(unknown, list) and not unknown,
         "instrumented receipt has unknown or missing provenance fields")


def check_instrumented_stamp(stamp, read, first):
    for key in ("playerEvaluationSerial", "unityEvaluationId"):
        value = stamp.get(key)
        need(int_at(value, 1), f"{read}.{key} missing or invalid")
        if first is not None:
            need(value == first[key], f"{read}.{key} changed across capture")

    frame0, frame1, alpha = (stamp.get(key) for key in ("frame0", "frame1", "alpha"))
    need(int_at(frame0) and int_at(frame1) and frame1 in (frame0, frame0 + 1),
         f"{read}: invalid sampler frame pair")
    need(scalar(alpha) and 0 <= alpha < 1 and (frame0 != frame1 or alpha == 0),
         f"{read}.alpha is invalid for the sampler frame pair")
    sample = stamp["samplePositionFrames"]
    need(abs(sample - (frame0 + alpha)) <= SAMPLE_TOLERANCE_FRAMES,
         f"{read}: sample position disagrees with sampler frame pair and alpha")
    if first is not None:
        for key in ("frame0", "frame1", "alpha", "samplePositionFrames"):
            need(stamp[key] == first[key], f"{read}.{key} changed across capture")


def check_provenance(plan, receipt, aux):
    proof = receipt.get("proof")
    need(isinstance(proof, dict),
         "missing same-callback provenance: active costume, source sample, BakeMesh stamps and topology")
    for key in ("origin", "buildSha256", "sourceSha256", "motionKey", "sourceFrame", "sourceFps"):
        need(type(proof[key]) is type(plan[key]) and proof[key] == plan[key], f"proof.{key} mismatch")
    instrumented = plan["origin"] == "instrumented"
    if instrumented:
        check_instrumented_proof(proof)
    need(aux["motionKey"] == plan["motionKey"], "motion key mismatch")
    need(type(aux["probeId"]) is int and aux["probeId"] == plan["probeId"], "probeId mismatch")
    for key in ("actorToken", "actorEpoch", "motionGeneration"):
        need(type(aux[key]) is int and aux[key] == plan[key], f"{key} mismatch")
    need(int_at(aux["unityFrame"]) and int_at(aux["poseSerial"], 1), "invalid evaluated tick")
    need(clock_close(aux["motionSourceTime"], plan["sourceFrame"] / plan["sourceFps"]),
         "reported motion source time does not match the requested source frame")
    need(clock_close(aux["clipTime"], plan["clipTime"]), "transport clipTime mismatch")
    first = None
    for read in READS:
        stamp = proof["reads"][read]
        for key in STAMP:
            need(type(stamp[key]) is int and stamp[key] == aux[key], f"{read}.{key} mismatches evaluated tick")
        need(type(stamp["sourceFrame"]) is int and stamp["sourceFrame"] == plan["sourceFrame"] and
             clock_close(stamp["sourceTime"], plan["sourceFrame"] / plan["sourceFps"]),
             f"{read}: evaluated source frame/time mismatch")
        sample = stamp["samplePositionFrames"]
        need(scalar(sample) and abs(sample - plan["sourceFrame"]) <= SAMPLE_TOLERANCE_FRAMES and
             abs(sample - stamp["sourceTime"] * plan["sourceFps"]) <= SAMPLE_TOLERANCE_FRAMES,
             f"{read}: actual sample position mismatch")
        if instrumented:
            check_instrumented_stamp(stamp, read, first)
            if first is None:
                first = stamp
    for stage in ("bindingBefore", "bindingAfter"):
        binding = proof[stage]
        for key in BINDING:
            need(type(binding[key]) is type(plan[key]) and binding[key] == plan[key],
                 f"{stage}.{key} mismatch")
        for key in ("rendererToken", "sharedMeshToken"):
            need(isinstance(binding[key], str) and binding[key].strip(), f"{stage}.{key} missing")
            need(binding[key] == proof["bindingBefore"][key], f"BakeMesh {key} changed")
        for key in ("rendererLocalToWorld", "forearmWorldToLocal"):
            observed = matrix(binding[key], f"{stage}.{key}")
            sampled = matrix(aux["wristMesh"][key], f"wristMesh.{key}")
            need(max(abs(a-b) for a,b in zip(observed, sampled)) <= POSITION_TOLERANCE_M,
                 f"{stage}.{key} disagrees with the captured matrix")


def check_bones(aux, prefix, elbow, wrist):
    positions = {}
    for bone in aux["bones"]:
        name = bone["name"]
        need(name not in positions, f"duplicate bone {name}")
        positions[name] = bone
    def observed_position(name):
        bone = positions[name]
        need(bone["status"] == "found", f"{name}: bone identity unavailable")
        for phase in ("beforeMotion", "afterMotion"):
            sample = bone[phase]
            q = vector(sample["localRotation"], 4, f"{name}.{phase}.localRotation")
            need(abs(math.hypot(*q) - 1) < BONE_TOLERANCE, f"{name}.{phase}: invalid rotation")
            vector(sample["worldPosition"], 3, f"{name}.{phase}.worldPosition")
        return bone["afterMotion"]["worldPosition"]
    anchors = {}
    for side in ("Left", "Right"):
        for suffix in ("Arm", "ForeArm", "Hand", "ForeArm_H", "ForeArm_Roll_H", "Hand_H"):
            name = side + suffix
            anchors[name] = observed_position(name)
    other = "Left" if prefix == "Right" else "Right"
    need(consistent_positions(elbow, anchors[prefix+"ForeArm"]) and
         consistent_positions(wrist, anchors[prefix+"Hand"]), "side/anchor mismatch")
    need(not (consistent_positions(elbow, anchors[other+"ForeArm"]) and
              consistent_positions(wrist, anchors[other+"Hand"])), "side anchors are ambiguous")


def check_mesh(plan, aux):
    mesh = aux["wristMesh"]
    need(mesh["status"] == "sampled" and mesh["phase"] == PHASE and
         mesh["kind"] == "sampled_geometry_only" and mesh["handDirectChildOfForearm"] is True,
         "incomplete sampled mesh or unexpected arm hierarchy")
    for key in ("renderer", "mesh", "vertexCount", "side"):
        need(type(mesh[key]) is type(plan[key]) and mesh[key] == plan[key], f"wristMesh.{key} mismatch")
    prefix, forearm_hid, hand_hid = ROLES[plan["side"]]
    need(mesh["forearmHid"] == forearm_hid and mesh["handHid"] == hand_hid, "side/Humanoid bone mismatch")
    indices = plan["indices"]
    need(mesh["planned"] == len(indices) and mesh["scanned"] == len(indices), "incomplete explicit index scan")
    need([row["index"] for row in mesh["vertices"]] == indices and
         all(type(row["index"]) is int for row in mesh["vertices"]), "fixed index order mismatch")

    check_coordinates(mesh, aux, prefix)


def check_coordinates(mesh, aux, prefix):
    r2w = matrix(mesh["rendererLocalToWorld"], "rendererLocalToWorld")
    w2a = matrix(mesh["forearmWorldToLocal"], "forearmWorldToLocal")
    elbow = vector(mesh["elbowWorld"], 3, "elbowWorld")
    wrist = vector(mesh["wristWorld"], 3, "wristWorld")
    axis = delta(wrist, elbow)
    length = math.hypot(*axis)
    need(0.02 <= length <= 1, "forearm anchors have invalid separation")
    check_bones(aux, prefix, elbow, wrist)
    local_elbow = point(w2a, elbow)
    need(math.hypot(*local_elbow) <= POSITION_TOLERANCE_M, "worldToForearm does not map elbow to origin")
    local_axis = delta(point(w2a, wrist), local_elbow)
    local_length = math.hypot(*local_axis)
    need(local_length > 1e-8, "forearm local axis is degenerate")
    reported_axis = vector(mesh["forearmLocalLongitudinalAxis"], 3, "forearmLocalLongitudinalAxis")
    need(math.dist(reported_axis, [value/local_length for value in local_axis]) <= 1.75e-4,
         "forearm local longitudinal axis mismatch")
    hand = vector(mesh["handWorldRotation"], 4, "handWorldRotation")
    need(abs(math.hypot(*hand) - 1) < BONE_TOLERANCE, "invalid hand world rotation")

    for row in mesh["vertices"]:
        world = point(r2w, vector(row["rendererLocal"], 3, "rendererLocal"))
        local = vector(row["forearmLocal"], 3, "forearmLocal")
        fraction = dot(delta(world, elbow), axis) / (length * length)
        radius = math.dist(world, [a + fraction*b for a, b in zip(elbow, axis)])
        need(consistent_positions(point(w2a, world), local), "renderer/world/forearm coordinates disagree")
        need(scalar(row["axisFraction"]) and
             abs(row["axisFraction"] - fraction) * length <= POSITION_TOLERANCE_M and
             scalar(row["axisDistanceMeters"]) and row["axisDistanceMeters"] >= 0 and
             abs(row["axisDistanceMeters"] - radius) <= POSITION_TOLERANCE_M,
             "reported axis fraction or radius disagrees with the sampled vertex")


def validate(plan, receipt):
    need(int_at(plan["receiptVersion"], 1) and plan["receiptVersion"] == 1 and
         int_at(receipt.get("receiptVersion"), 1) and receipt["receiptVersion"] == 1,
         "missing or unsupported receiptVersion (raw 9f5c5ec records are provisional)")
    need(plan["origin"] in ("fixture", "instrumented"), "unsupported evidence origin")
    for key in ("buildSha256", "sourceSha256", "topologySha256", "restOrderSha256"):
        need(digest(plan[key]), f"expected plan.{key} digest")
    for key in ("character", "costumeAssetId", "motionKey", "renderer", "mesh"):
        need(isinstance(plan[key], str) and bool(plan[key].strip()), f"expected plan.{key} identity")
    need(plan["side"] in ROLES and scalar(plan["clipTime"]), "invalid side or transport clipTime")
    for key in ("sourceFps", "probeId", "actorToken", "actorEpoch", "motionGeneration", "vertexCount"):
        need(int_at(plan[key], 1), f"plan.{key} is not a positive integer")
    need(int_at(plan["sourceFrame"]), "invalid plan.sourceFrame")
    indices = plan["indices"]
    need(isinstance(indices, list) and 1 <= len(indices) <= 128 and
         all(int_at(i) and i < plan["vertexCount"] for i in indices) and len(set(indices)) == len(indices),
         "invalid or duplicate fixed indices in plan")
    aux = receipt["aux"]
    need(aux["ok"] is True and aux["status"] == "captured" and aux["hierarchyTruncated"] is False,
         "not a complete pose capture")
    check_provenance(plan, receipt, aux)
    check_mesh(plan, aux)
    return {"status": "validated_fixture" if plan["origin"] == "fixture" else "receipt_checked",
            "sceneEvidence": False, "declaredOrigin": plan["origin"],
            "sourceFrame": plan["sourceFrame"], "side": plan["side"],
            "unityFrame": aux["unityFrame"], "verifiedIndices": len(indices)}


def unique_keys(items):
    result = {}
    for key, value in items:
        need(key not in result, f"duplicate JSON key: {key}")
        result[key] = value
    return result


def invalid_constant(token):
    raise ValueError(f"unsupported number: {token}")


def read(path):
    with path.open(encoding="utf-8-sig") as file:
        return json.load(file, object_pairs_hook=unique_keys, parse_constant=invalid_constant)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path, help="independently established expected case")
    parser.add_argument("receipt", type=Path, help="saved single-callback receipt")
    options = parser.parse_args()
    try:
        print(json.dumps(validate(read(options.plan), read(options.receipt)), allow_nan=False))
    except (KeyError, OSError, TypeError, ValueError, OverflowError) as error:
        print(f"capture receipt rejected: {error}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
