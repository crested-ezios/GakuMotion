namespace GakuMotion.VmdImporter.Native;

using System.Numerics;
using GakuMotion.VmdImporter.Core;
using GakuMotion.VmdImporter.Output;
using GakuMotion.VmdImporter.Vmd;

/// <summary>
/// Source-specific compatibility for the verified 60 Hz Boom Boom Pow recording.
/// Its Center translation carries the original Official horizontal pelvis motion.
/// </summary>
internal static class OfficialBoomRoot
{
    private const string SourceSha256 = "92c6b2f83070eddc11f310dfd9a635dfe0b063e9c5bf53b0dbfe5f29fecfa23a";
    private const float Fps = 60f;
    private const int FrameCount = 9443;
    internal const float EvaluatedMetersPerUnit = 0.080f;
    private const float RecordedMetersPerUnit = 0.07795f;

    internal static bool Matches(string sha256, float sourceFps, float outputFps, uint sourceEndFrame) =>
        sha256 == SourceSha256 && sourceFps == Fps && outputFps == Fps &&
        sourceEndFrame == FrameCount - 1;

    internal static void Apply(GkClipData clip, IReadOnlyList<BoneKeyframe> centerKeys)
    {
        if (clip.Fps != Fps || clip.TotalFrames != FrameCount ||
            clip.RootPositions.Length != FrameCount || centerKeys.Count == 0)
            throw new InvalidDataException("Unexpected frame layout for the verified Official Boom Boom Pow body.");

        var (positions, _) = MotionSampling.SampleBoneKeyframes(
            centerKeys, clip.TotalFrames, RotationInterpolationMode.NormalizedComponent);
        Vector3 first = Math32.ToUnityPosition(positions[0]) * EvaluatedMetersPerUnit;
        // The verified bake normalizes the 0.08 float32 Center samples before
        // applying the recorded horizontal scale. Keep that rounding order.
        const double ratio = (double)RecordedMetersPerUnit / EvaluatedMetersPerUnit;
        Vector3[] root = clip.RootPositions;
        for (int frame = 0; frame < root.Length; frame++)
        {
            Vector3 relative = Math32.ToUnityPosition(positions[frame]) * EvaluatedMetersPerUnit - first;
            root[frame].X = (float)(relative.X * ratio);
            root[frame].Z = (float)(relative.Z * ratio);
        }

        // The scale field describes the retained evaluator, including the Y track.
        clip.RootScale = EvaluatedMetersPerUnit;
    }
}
