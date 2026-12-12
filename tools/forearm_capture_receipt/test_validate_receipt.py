"""Fake receipts whose geometry is intentionally unrelated to any game asset."""
import contextlib
import hashlib
import io
import json
import struct
import unittest
from unittest.mock import patch

import validate_receipt as gate


def topology_digest(indices):
    """One synthetic triangle submesh, with baseVertex already applied."""
    header = (6, 1, 0, 0, len(indices))
    return hashlib.sha256(b"gkm-topology-v1\0" + struct.pack(
        "<" + "I"*(len(header)+len(indices)), *header, *indices)).hexdigest()


def translate(x):
    return [1, 0, 0, x, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]


def fixture(side="right"):
    sign = 1 if side == "right" else -1
    elbow, wrist = [sign*2, 0, 0], [sign*2.2, 0, 0]
    renderer_to_world, world_to_fore = translate(sign*2), translate(-sign*2)
    plan = {
        "receiptVersion": 1, "origin": "fixture", "buildSha256": "1"*64,
        "sourceSha256": "2"*64, "motionKey": "SyntheticPinnedSleeve", "sourceFrame": 79,
        "sourceFps": 30, "clipTime": 2.75, "probeId": 91, "actorToken": 42, "actorEpoch": 5,
        "motionGeneration": 8, "character": "SyntheticActor", "costumeAssetId": "synthetic-coat",
        "renderer": "same-name", "mesh": "same-name", "vertexCount": 6,
        "topologySha256": topology_digest((0, 1, 2, 0, 2, 3)),
        "restOrderSha256": "3"*64, "side": side, "indices": [0, 3, 5],
    }
    stamp = {"unityFrame": 655, "poseSerial": 998,
             **{key: plan[key] for key in ("probeId", "actorToken", "actorEpoch", "motionGeneration")},
             "sourceFrame": plan["sourceFrame"], "sourceTime": plan["sourceFrame"] / plan["sourceFps"],
             "samplePositionFrames": float(plan["sourceFrame"])}
    binding = {**{key: plan[key] for key in gate.BINDING}, "rendererToken": "renderer-18", "sharedMeshToken": "mesh-46",
               "rendererLocalToWorld": renderer_to_world, "forearmWorldToLocal": world_to_fore}
    proof = {**{key: plan[key] for key in ("origin", "buildSha256", "sourceSha256", "motionKey", "sourceFrame", "sourceFps")},
             "reads": {name: stamp for name in ("pose", "bakeBefore", "bakeAfter")},
             "bindingBefore": binding, "bindingAfter": binding}

    bones = []
    for anatomy, bone_sign in (("Left", -1), ("Right", 1)):
        for name, x in (("Arm", 1.8), ("ForeArm", 2), ("Hand", 2.2), ("ForeArm_H", 2),
                        ("ForeArm_Roll_H", 2.1), ("Hand_H", 2.2)):
            pose = {"localRotation": [0, 0, 0, 1], "worldPosition": [bone_sign*x, 0, 0]}
            bones.append({"name": anatomy + name, "status": "found",
                          "beforeMotion": pose, "afterMotion": pose})
    vertices = []
    for i, t in zip(plan["indices"], (0.1, 0.4, 0.9)):
        local = [sign*0.2*t, 0.035, 0.0]
        vertices.append({"index": i, "rendererLocal": local, "forearmLocal": local,
                         "axisFraction": t, "axisDistanceMeters": 0.035})
    aux = {"ok": True, "status": "captured", "hierarchyTruncated": False,
           **{key: stamp[key] for key in gate.STAMP},
           "motionKey": plan["motionKey"],
           "motionSourceTime": stamp["sourceTime"], "clipTime": plan["clipTime"], "bones": bones,
           "wristMesh": {"status": "sampled", "phase": gate.PHASE, "kind": "sampled_geometry_only",
                         **{key: plan[key] for key in ("side", "renderer", "mesh", "vertexCount")},
                         "forearmHid": 16 if side == "right" else 15,
                         "handHid": 18 if side == "right" else 17,
                         "handDirectChildOfForearm": True, "handWorldRotation": [0, 0, 0, 1],
                         "rendererLocalToWorld": renderer_to_world, "forearmWorldToLocal": world_to_fore,
                         "elbowWorld": elbow, "wristWorld": wrist, "forearmLocalLongitudinalAxis": [sign, 0, 0],
                         "scanned": 3, "planned": 3, "vertices": vertices}}
    # Real file parsing does not alias pieces of the receipt; emulate that boundary.
    return plan, json.loads(json.dumps({"receiptVersion": 1, "proof": proof, "aux": aux}))


def instrumented_fixture(side="right", *, provisional=False):
    """Model the envelope using synthetic IDs only."""
    plan, receipt = fixture(side)
    proof = receipt["proof"]
    plan["origin"] = proof["origin"] = "instrumented"
    proof.update(runtimeContract=gate.RUNTIME_CONTRACT,
                 readStatus="provisional" if provisional else "observed",
                 unknown=["unityEvaluationId"] if provisional else [])
    for stamp in proof["reads"].values():
        stamp.update(playerEvaluationSerial=1098,
                     unityEvaluationId=None if provisional else 73,
                     frame0=plan["sourceFrame"], frame1=plan["sourceFrame"] + 1, alpha=0.0)
    return plan, receipt


class ReceiptTest(unittest.TestCase):
    def setUp(self):
        self.plan, self.receipt = fixture()
        self.mesh = self.receipt["aux"]["wristMesh"]
        self.proof = self.receipt["proof"]

    def cli(self):
        stdout, stderr = io.StringIO(), io.StringIO()
        with patch.object(gate, "read", side_effect=(self.plan, self.receipt)), \
             patch.object(gate.sys, "argv", ["receipt", "plan.json", "receipt.json"]), \
             contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
            code = gate.main()
        return code, stdout.getvalue(), stderr.getvalue()

    def reject(self, message):
        code, output, error = self.cli()
        self.assertEqual(code, 2)
        self.assertEqual(output, "")
        self.assertIn(message, error)

    def test_valid_fixture_and_left_case(self):
        code, output, error = self.cli()
        self.assertEqual((code, error), (0, ""))
        self.assertEqual(json.loads(output)["status"], "validated_fixture")
        self.assertFalse(json.loads(output)["sceneEvidence"])
        self.assertEqual(gate.validate(*fixture("left"))["side"], "left")

    def test_wrong_source_frame(self):
        self.proof["reads"]["bakeBefore"]["sourceFrame"] = 80
        self.proof["reads"]["bakeBefore"]["sourceTime"] = 80/30
        self.reject("evaluated source frame/time mismatch")

    def test_interpolated_sample_is_not_the_requested_integer_frame(self):
        self.proof["reads"]["pose"]["samplePositionFrames"] += 0.15
        self.reject("actual sample position mismatch")

    def test_wrong_unity_frame(self):
        self.proof["reads"]["bakeAfter"]["unityFrame"] += 1
        self.reject("bakeAfter.unityFrame")

    def test_wrong_pose_serial(self):
        self.proof["reads"]["pose"]["poseSerial"] += 1
        self.reject("pose.poseSerial")

    def test_wrong_actor_epoch(self):
        self.receipt["aux"]["actorEpoch"] += 1
        self.reject("actorEpoch mismatch")

    def test_wrong_probe_handshake(self):
        self.receipt["aux"]["probeId"] += 1
        self.reject("probeId mismatch")

    def test_bake_receipt_from_another_probe(self):
        self.proof["reads"]["bakeAfter"]["probeId"] += 1
        self.reject("bakeAfter.probeId")

    def test_declared_instrumented_origin_does_not_publish_scene_evidence(self):
        self.plan, self.receipt = instrumented_fixture()
        code, output, error = self.cli()
        self.assertEqual((code, error), (0, ""))
        self.assertEqual(json.loads(output)["status"], "receipt_checked")
        self.assertFalse(json.loads(output)["sceneEvidence"])

    def test_legacy_instrumented_relabel_is_rejected(self):
        self.plan["origin"] = self.proof["origin"] = "instrumented"
        self.reject("runtimeContract")

    def test_runtime_provisional_has_no_stdout(self):
        self.plan, self.receipt = instrumented_fixture(provisional=True)
        self.reject("provisional")

    def test_observed_runtime_requires_empty_unknown_list(self):
        for unknown in (["unobservedCostume"], None, {}):
            with self.subTest(unknown=unknown):
                self.plan, self.receipt = instrumented_fixture()
                self.receipt["proof"]["unknown"] = unknown
                self.reject("unknown or missing provenance fields")
        del self.receipt["proof"]["unknown"]
        self.reject("unknown or missing provenance fields")

    def test_observed_runtime_requires_native_id_in_each_stamp(self):
        for stage in gate.READS:
            for bad_id in (None, False, 0, -4, 73.0, "73"):
                with self.subTest(stage=stage, bad_id=bad_id):
                    self.plan, self.receipt = instrumented_fixture()
                    self.receipt["proof"]["reads"][stage]["unityEvaluationId"] = bad_id
                    self.reject(f"{stage}.unityEvaluationId missing or invalid")
            del self.receipt["proof"]["reads"][stage]["unityEvaluationId"]
            self.reject(f"{stage}.unityEvaluationId missing or invalid")

    def test_observed_runtime_requires_all_three_matching_evaluation_stamps(self):
        for key in ("unityEvaluationId", "playerEvaluationSerial"):
            with self.subTest(key=key):
                self.plan, self.receipt = instrumented_fixture()
                self.receipt["proof"]["reads"]["bakeAfter"][key] += 1
                self.reject(f"bakeAfter.{key} changed across capture")
        self.receipt["proof"]["reads"]["bakeAfter"]["playerEvaluationSerial"] = None
        self.reject("bakeAfter.playerEvaluationSerial missing or invalid")

    def test_observed_runtime_checks_actual_sampler_pair_and_alpha(self):
        for edits, diagnostic in (
            ({"frame0": False}, "invalid sampler frame pair"),
            ({"frame1": 81}, "invalid sampler frame pair"),
            ({"alpha": 1.0}, "alpha is invalid"),
            ({"frame1": 79, "alpha": 0.5}, "alpha is invalid"),
            ({"alpha": 0.5}, "sample position disagrees with sampler frame pair"),
            ({"frame1": 79}, "frame1 changed across capture"),
        ):
            with self.subTest(edits=edits):
                self.plan, self.receipt = instrumented_fixture()
                self.receipt["proof"]["reads"]["bakeBefore"].update(edits)
                self.reject(diagnostic)

    def test_mixed_costume_same_actor_and_mesh_name(self):
        for key in ("bindingBefore", "bindingAfter"):
            self.proof[key]["costumeAssetId"] = "another-coat"
        self.reject("costumeAssetId mismatch")

    def test_same_name_count_and_tokens_retriangulated_mesh(self):
        new = topology_digest((0, 1, 3, 1, 2, 3))
        self.assertNotEqual(new, self.plan["topologySha256"])
        for key in ("bindingBefore", "bindingAfter"):
            self.proof[key]["topologySha256"] = new
        self.reject("topologySha256 mismatch")

    def test_topology_changes_after_bake(self):
        self.proof["bindingAfter"]["topologySha256"] = topology_digest((0, 1, 3, 1, 2, 3))
        self.reject("bindingAfter.topologySha256 mismatch")

    def test_shared_mesh_instance_replaced_during_bake(self):
        self.proof["bindingAfter"]["sharedMeshToken"] = "mesh-replacement"
        self.reject("sharedMeshToken changed")

    def test_matched_labels_and_hids_cannot_hide_wrong_arm(self):
        self.mesh["elbowWorld"], self.mesh["wristWorld"] = [-2, 0, 0], [-2.2, 0, 0]
        self.reject("side/anchor mismatch")

    def test_matrix_after_bake_changes(self):
        self.proof["bindingAfter"]["forearmWorldToLocal"][3] += .001
        self.reject("bindingAfter.forearmWorldToLocal disagrees")

    def test_forearm_local_vertex_disagrees_with_chain(self):
        self.mesh["vertices"][0]["forearmLocal"][1] += .001
        self.reject("renderer/world/forearm coordinates disagree")

    def test_fixed_index_order_changes_at_same_count(self):
        self.mesh["vertices"][0], self.mesh["vertices"][1] = self.mesh["vertices"][1], self.mesh["vertices"][0]
        self.reject("fixed index order mismatch")

    def test_raw_receipt_without_provenance_cannot_pass(self):
        del self.receipt["proof"]
        self.reject("missing same-callback provenance")

    def test_dual_side_anchors_are_ambiguous(self):
        for bone in self.receipt["aux"]["bones"]:
            if bone["name"] in ("LeftForeArm", "LeftHand"):
                bone["afterMotion"]["worldPosition"][0] *= -1
        self.reject("side anchors are ambiguous")

    def test_duplicate_fields_cannot_override_identity(self):
        with self.assertRaisesRegex(ValueError, "duplicate JSON key"):
            json.loads('{"side":"left","side":"right"}', object_pairs_hook=gate.unique_keys)
