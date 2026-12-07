"""Exercise the optional sleeve ROI and camera contract without Unity."""
from copy import deepcopy
import unittest

from validate_wrist_surface import CAMERA_SCOPE, validate


IDENTITY = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]
PERSPECTIVE = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1.02, -0.202, 0, 0, -1, 0]


def receipt():
    aux = dict(probeId=1, unityFrame=2, poseSerial=3, actorToken=4, actorEpoch=5, motionGeneration=6)
    stamp = dict(aux, actorInstanceId=-7, playerEvaluationSerial=8, unityEvaluationId=None,
                 sourceFrame=79, sourceFps=30, sourceTime=79/30, samplePositionFrames=79,
                 frame0=79, frame1=80, alpha=0)
    binding = dict(renderer="body-renderer", mesh="body", vertexCount=3, rendererToken="9",
                   sharedMeshToken="10", rendererLocalToWorld=IDENTITY.copy(), costumeAssetId=None)
    proof = dict(runtimeContract="gakumotion-wrist-capture/v1", sourceFrame=79, sourceFps=30,
                 reads={key: deepcopy(stamp) for key in ("pose", "bakeBefore", "bakeAfter")},
                 bindingBefore=deepcopy(binding), bindingAfter=deepcopy(binding))
    points = [dict(index=i, rendererLocal=xyz) for i, xyz in enumerate(
        ([0, 0, -2], [0.04, 0, -2], [0, 0.06, -2]))]
    camera = dict(status="observed", scope=CAMERA_SCOPE, instanceToken="42", worldToCamera=IDENTITY.copy(),
                  projection=PERSPECTIVE.copy(), pixelWidth=200, pixelHeight=100)
    surface = dict(
        kind="baked_scratch_elbow_roi", surfaceEnd=deepcopy(stamp),
        roi=dict(axisMinInclusive=-0.36, axisMaxExclusive=0.36, radiusMaxMeters=0.09),
        vertices=dict(status="complete", sourceCount=3, inspected=3, insideRoi=3, emittedCount=3, points=points),
        normals=dict(status="complete", sourceCount=3, emittedCount=3,
                     points=[dict(index=i, rendererLocal=[0, 0, 1]) for i in range(3)]),
        triangles=dict(status="complete", emittedCount=1, sourceIndexCount=3, inspectedIndices=3,
                       sourceIndexCountComplete=True, insideRoi=1, submeshCount=1,
                       faces=[dict(submesh=0, indices=[0, 1, 2])]),
        cameraBefore=deepcopy(camera), cameraAfter=deepcopy(camera))
    aux["wristMesh"] = dict(binding, status="sampled", phase="after_motion_and_secondary_callbacks", side="left",
                            forearmHid=15, handHid=17, elbowWorld=[0, 0, -2], wristWorld=[0, 0.2, -2],
                            surface=surface)
    return dict(receiptVersion=1, aux=aux, proof=proof), surface


class SurfaceTests(unittest.TestCase):
    def test_perspective_and_scope(self):
        sample, _ = receipt()
        result = validate(sample, "left", 79)
        self.assertTrue(result["localSurfaceWithNormalsAvailable"])
        self.assertFalse(result["nativeEvaluatorIdObserved"])
        self.assertFalse(result["screenshotProjectionVerified"])
        self.assertEqual(result["camera"]["screenPoints"], [
            dict(index=0, viewportPixelsBottomLeft=[100, 50]),
            dict(index=1, viewportPixelsBottomLeft=[102, 50]),
            dict(index=2, viewportPixelsBottomLeft=[100, 51.5]),
        ])

    def test_unavailable_channels_preserve_position_readback(self):
        sample, surface = receipt()
        surface["triangles"].update(status="budget_exhausted", emittedCount=0, faces=[])
        surface["normals"].update(status="normals_absent", emittedCount=0, points=[])
        surface["cameraAfter"]["status"] = "main_camera_unavailable"
        result = validate(sample, "left", 79)
        self.assertTrue(result["positionsCompleteInRoi"])
        self.assertFalse(result["localSurfaceWithNormalsAvailable"])
        self.assertEqual(result["camera"]["status"], "unavailable")

    def test_thinned_vertices_are_not_complete(self):
        sample, surface = receipt()
        surface["vertices"]["status"] = "vertex_cap_exceeded"
        surface["triangles"]["status"] = "complete_for_emitted_subset"
        self.assertFalse(validate(sample, "left", 79)["localSurfaceWithNormalsAvailable"])

    def test_adjacent_frame_and_changed_evaluation_are_rejected(self):
        sample, surface = receipt()
        with self.assertRaisesRegex(ValueError, "unexpected source frame"):
            validate(sample, "left", 80)
        surface["surfaceEnd"]["playerEvaluationSerial"] += 1
        with self.assertRaisesRegex(ValueError, "playerEvaluationSerial"):
            validate(sample, "left", 79)

    def test_side_and_changed_binding_are_rejected(self):
        sample, _ = receipt()
        with self.assertRaisesRegex(ValueError, "capture side"):
            validate(sample, "right", 79)
        sample["proof"]["bindingAfter"]["costumeAssetId"] = "different"
        with self.assertRaisesRegex(ValueError, "costumeAssetId changed"):
            validate(sample, "left", 79)

    def test_frustum_rejects_points_behind_camera(self):
        sample, surface = receipt()
        for xyz in [row["rendererLocal"] for row in surface["vertices"]["points"]]:
            xyz[2] = 2
        sample["aux"]["wristMesh"].update(elbowWorld=[0, 0, 2], wristWorld=[0, 0.2, 2])
        self.assertEqual(validate(sample, "left", 79)["camera"]["outsideFrustumOrBehind"], 3)

    def test_camera_change_is_rejected(self):
        sample, surface = receipt()
        surface["cameraAfter"]["projection"][0] = 2
        with self.assertRaisesRegex(ValueError, "camera projection changed"):
            validate(sample, "left", 79)

    def test_bad_triangle_is_rejected(self):
        sample, surface = receipt()
        surface["triangles"]["faces"][0]["indices"] = [0, 1, 7]
        with self.assertRaisesRegex(ValueError, "uncaptured vertex"):
            validate(sample, "left", 79)


if __name__ == "__main__":
    unittest.main()