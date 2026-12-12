using System.Numerics;
using GakuMotion.VmdImporter.Native;
using GakuMotion.VmdImporter.Output;
using GakuMotion.VmdImporter.Vmd;

internal static class OfficialBoomRootTests
{
    internal static void Run(Action<bool, string> check)
    {
        const string sourceHash = "92c6b2f83070eddc11f310dfd9a635dfe0b063e9c5bf53b0dbfe5f29fecfa23a";
        check(OfficialBoomRoot.Matches(sourceHash, 60, 60, 9442),
            "the authenticated Official recording activates horizontal root restoration");
        check(!OfficialBoomRoot.Matches(new string('0', 64), 60, 60, 9442) &&
              !OfficialBoomRoot.Matches(sourceHash, 30, 60, 9442) &&
              !OfficialBoomRoot.Matches(sourceHash, 60, 30, 9442) &&
              !OfficialBoomRoot.Matches(sourceHash, 60, 60, 9441),
            "unrelated sources and unverified clocks remain on the ordinary bake");

        var roots = Enumerable.Range(0, 9443).Select(f => new Vector3(f, f * .001f, -f)).ToArray();
        var yBefore = roots.Select(v => BitConverter.SingleToInt32Bits(v.Y)).ToArray();
        var clip = new GkClipData(60) { TotalFrames = roots.Length, RootPositions = roots };
        var linear = new BezierControlPoints(0, 0, 1, 1);
        const string center = "センター";
        BoneKeyframe[] keys =
        [
            new(center, 0, new Vector3(25.21851f, 3f, 84.92761f),
                Quaternion.Identity, linear, linear, linear, linear),
            new(center, 2, new Vector3(26.12039f, 7f, 83.45172f),
                Quaternion.CreateFromAxisAngle(Vector3.UnitZ, 1f), linear, linear, linear, linear)
        ];
        OfficialBoomRoot.Apply(clip, keys);

        check(roots.Select(v => BitConverter.SingleToInt32Bits(v.Y)).SequenceEqual(yBefore) &&
              roots[0].X == 0f && roots[0].Z == 0f && clip.RootScale == 0.080f,
            "the Official correction preserves frame-zero placement and all baked vertical samples");
        const double ratio = (double)0.07795f / 0.080f;
        static float Expected(float first, float last, double factor) =>
            (float)((-last * .080f - -first * .080f) * factor);
        check(BitConverter.SingleToInt32Bits(roots[2].X) ==
              BitConverter.SingleToInt32Bits(Expected(keys[0].Position.X, keys[1].Position.X, ratio)) &&
              BitConverter.SingleToInt32Bits(roots[2].Z) ==
              BitConverter.SingleToInt32Bits(Expected(keys[0].Position.Z, keys[1].Position.Z, ratio)) &&
              roots[1].X < 0f && roots[1].X > roots[2].X &&
              roots[1].Z > 0f && roots[1].Z < roots[2].Z,
            "Center translation keeps its direction and source interpolation with the recorded rounding");
    }
}
