namespace GakuMotion.VmdImporter.Native.Pipeline;

using System.Numerics;
using GakuMotion.VmdImporter.Core;
using GakuMotion.VmdImporter.Native.Timebase;
using GakuMotion.VmdImporter.Output;
using GakuMotion.VmdImporter.Rig;
using GakuMotion.VmdImporter.Vmd;

internal static class SourceArmTwistReader
{
    internal const int ChannelCount = 4;
    internal const int MaxFrames = 4_000_000;
    private const double MinimumProjection = 0.25;

    // Frame-major channel order is part of the native ABI.
    private static readonly (string Bone, int ParentHid)[] Channels =
    [
        ("左腕捩", 13), ("左手捩", 15), ("右腕捩", 14), ("右手捩", 16),
    ];

    private static readonly Lazy<Quaternion[]> Alignments = new(() =>
    {
        var rig = new VirtualMMDRig(useSourceSkeleton: true);
        // The standard arm directions in FrameAlignment are independent of motion.
        var alignment = FrameAlignment.BuildFrameAlignment(rig,
            new Dictionary<string, Quaternion>(), new Dictionary<string, Vector3>());
        return Channels.Select(channel => alignment[channel.ParentHid]).ToArray();
    });

    internal static bool ValidDimensions(float sourceFps, float clipFps, int frames) =>
        float.IsFinite(sourceFps) && sourceFps > 0 && float.IsFinite(clipFps) && clipFps > 0 &&
        frames > 0 && frames <= MaxFrames;

    internal static float[] Sample(VmdMotion motion, float sourceFps, float clipFps, int frames,
        ReadOnlySpan<float> targetAxes)
    {
        if (!ValidDimensions(sourceFps, clipFps, frames) || targetAxes.Length != ChannelCount * 3)
            throw new ArgumentException("Invalid arm twist dimensions");

        Span<Vector3> axes = stackalloc Vector3[ChannelCount];
        for (int channel = 0; channel < ChannelCount; channel++)
        {
            int axis = channel * 3;
            var direction = new Vector3(targetAxes[axis], targetAxes[axis + 1], targetAxes[axis + 2]);
            float length = direction.Length();
            if (!float.IsFinite(length) || length <= 1e-8f)
                throw new ArgumentException("Arm twist axes must be nonzero and finite", nameof(targetAxes));
            axes[channel] = direction / length;
        }

        double step = ClipTimebase.IsIdentity(sourceFps, clipFps) ? 1.0 : (double)sourceFps / clipFps;
        var values = new float[frames * ChannelCount];
        for (int channel = 0; channel < Channels.Length; channel++)
        {
            if (!motion.BoneKeyframes.TryGetValue(Channels[channel].Bone, out var keys) || keys.Count == 0)
                continue;

            // Sample integral source ticks through the same public rig path used by the clip.
            // The final authored key holds through later VMD tracks and the clip tail.
            double sourceEnd = Math.Min(Math.Ceiling((frames - 1) * step), keys[^1].Frame);
            if (sourceEnd >= MaxFrames) throw new ArgumentException("Arm twist source span is too long");
            var (_, rotations) = MotionSampling.SampleBoneKeyframes(keys, (int)sourceEnd + 1,
                RotationInterpolationMode.NormalizedComponent);
            float[] degrees = ProjectChannel(rotations, Alignments.Value[channel], axes[channel]);

            for (int frame = 0; frame < frames; frame++)
            {
                double position = Math.Min(frame * step, degrees.Length - 1);
                int low = (int)position;
                int high = Math.Min(low + 1, degrees.Length - 1);
                values[frame * ChannelCount + channel] =
                    degrees[low] + (degrees[high] - degrees[low]) * (float)(position - low);
            }
        }
        return values;
    }

    private static float[] ProjectChannel(Quaternion[] rotations, Quaternion parentAlignment, Vector3 axis)
    {
        var degrees = new float[rotations.Length];
        Quaternion inverseAlignment = Quaternion.Inverse(parentAlignment);
        double? previous = null;
        double unwrapped = 0;
        for (int frame = 0; frame < rotations.Length; frame++)
        {
            // The articulated source twist precedes the child joint. Its contribution to
            // the child's canonical target local is inv(K_parent) * twist * K_parent.
            // Parent motion, child pose and child alignment cancel in the omission delta.
            Quaternion source = Math32.ToUnityRotation(rotations[frame]);
            Quaternion delta = Math32.NormalizeQuaternionWxyz(inverseAlignment * source * parentAlignment);
            double projection = Vector3.Dot(new Vector3(delta.X, delta.Y, delta.Z), axis);
            double w = delta.W;
            if (projection * projection + w * w < MinimumProjection * MinimumProjection)
            {
                // A near-orthogonal half-turn has no stable axial phase. Restart unwrap
                // at the next reliable sample so it cannot bridge this discontinuity.
                previous = null;
                continue;
            }
            double principal = Math.IEEERemainder(2.0 * Math.Atan2(projection, w) * (180.0 / Math.PI), 360.0);
            unwrapped = previous.HasValue
                ? unwrapped + Math.IEEERemainder(principal - previous.Value, 360.0)
                : principal;
            degrees[frame] = (float)unwrapped;
            previous = principal;
        }
        return degrees;
    }
}
