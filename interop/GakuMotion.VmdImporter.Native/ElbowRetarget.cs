namespace GakuMotion.VmdImporter.Native;

using System.Numerics;
using GakuMotion.VmdImporter.Output;

// The target arms extend along +/-X. FrameAlignment already mirrors the right
// chain by Rx(pi), so both elbows flex around local +Y. Work in the shoulder
// parent's space, independently of actor placement and playback order.
internal static class ElbowRetarget
{
    private const float Rad = MathF.PI / 180;
    private static int Slot(GkClipData clip, int id) => clip.Bones.FindIndex(b => b.HumanoidId == id);

    // A source arm twist between 腕 and ひじ is folded into the target elbow
    // by the shorter humanoid chain. Recover the leading X rotation in
    // F = Rx(roll) Ry(flexion) Rx(pronation) from the forearm direction.
    // No Euler extraction from the upper arm and no wrist roll redistribution.
    private static float Roll(Quaternion lower)
    {
        Vector3 v = Vector3.Transform(Vector3.UnitX, lower);
        // The bending plane is undefined near extension or full folding.
        if (v.Y * v.Y + v.Z * v.Z < 0.067f) return float.NaN; // sin(15 deg)^2
        float a = MathF.Atan2(v.Y, -v.Z);
        // A pure negative bend can have the very same projected plane as
        // a half-turn. Don't create axial twist where there was none.
        // Compare |sin(roll/2)| before and after removing the leading X.
        float remaining = MathF.Cos(a * .5f) * lower.X - MathF.Sin(a * .5f) * lower.W;
        if (MathF.Abs(remaining) > MathF.Abs(lower.X) + .1f) return float.NaN;
        // Allow ordinary carrying angles. Only recenter a clearly off-axis hinge.
        float t = Math.Clamp((MathF.Abs(a) / Rad - 15) / 30, 0, 1);
        return a * t * t * (3 - 2 * t);
    }

    private static float ShortArc(float a, float b, float t) =>
        a + MathF.IEEERemainder(b - a, 2 * MathF.PI) * t;

    private static void FillExtension(float[] angles, int begin, int end, int fade)
    {
        bool left = begin > 0, right = end < angles.Length;
        float a = left ? angles[begin - 1] : 0, b = right ? angles[end] : 0;
        for (int i = begin; i < end; i++)
        {
            if (left && right && end - begin < 2 * fade)
                angles[i] = ShortArc(a, b, (i - begin + 1f) / (end - begin + 1));
            else if (left && i - begin < fade)
                angles[i] = a * (1 - (i - begin + 1f) / fade);
            else if (right && end - i <= fade)
                angles[i] = b * (1 - (end - i) / (float)fade);
            else angles[i] = 0;
        }
    }

    // Run on the final sample grid: independent per-bone resampling after a
    // transfer would no longer guarantee the same hand pose at the new ticks.
    internal static int AlignHinges(GkClipData clip)
    {
        int changed = 0;
        var q = clip.BoneDeltas;
        var angles = new float[clip.TotalFrames];
        int fade = Math.Max(2, (int)MathF.Ceiling(clip.Fps * .2f));
        for (int side = 0; side < 2; side++)
        {
            int upper = Slot(clip, 13 + side), lower = Slot(clip, 15 + side);
            if (upper < 0 || lower < 0) continue;
            for (int i = 0; i < angles.Length; i++) angles[i] = Roll(q[i, lower]);
            for (int i = 0; i < angles.Length;)
            {
                if (float.IsFinite(angles[i])) { i++; continue; }
                int begin = i;
                while (i < angles.Length && !float.IsFinite(angles[i])) i++;
                FillExtension(angles, begin, i, fade);
            }

            for (int i = 0; i < angles.Length; i++)
            {
                if (MathF.Abs(angles[i]) < 1e-6f) continue;
                var twist = Quaternion.CreateFromAxisAngle(Vector3.UnitX, angles[i]);
                // U'X = UX and U'F' = UF. Elbow and wrist positions and the
                // entire hand frame survive even when the bend reverses sides.
                q[i, upper] = Quaternion.Normalize(q[i, upper] * twist);
                q[i, lower] = Quaternion.Normalize(Quaternion.Conjugate(twist) * q[i, lower]);
                changed++;
            }
        }
        return changed;
    }

    // A pole flip is a different failure: the elbow itself changes sides while
    // the raised wrist and palm remain steady. Repair only a brief excursion
    // bracketed by two agreeing poses. A held pose, a reach or a cut survives.
    private readonly record struct Pose(Quaternion Shoulder, Quaternion Upper, Quaternion Fore,
        Quaternion Palm, Vector3 Wrist, Vector3 Pole);

    private static Quaternion Aim(Quaternion reference, Vector3 axis, Vector3 direction)
    {
        Vector3 from = Vector3.Transform(axis, reference);
        var delta = new Quaternion(Vector3.Cross(from, direction), 1 + Vector3.Dot(from, direction));
        return Quaternion.Normalize(delta * reference);
    }

    internal static int RepairFlips(GkClipData clip)
    {
        int count = 0;
        var q = clip.BoneDeltas;
        int window = Math.Max(1, (int)MathF.Round(clip.Fps / 15));
        for (int side = 0; side < 2; side++)
        {
            int s = Slot(clip, 11 + side), u = Slot(clip, 13 + side);
            int f = Slot(clip, 15 + side), h = Slot(clip, 17 + side);
            if (s < 0 || u < 0 || f < 0 || h < 0) continue;
            Vector3 axis = side == 0 ? -Vector3.UnitX : Vector3.UnitX;
            Pose Read(int i)
            {
                Quaternion shoulder = q[i, s], upper = shoulder * q[i, u], fore = upper * q[i, f];
                Vector3 elbow = Vector3.Transform(axis, upper) * HandContactRetarget.UpperLength;
                Vector3 wrist = elbow + Vector3.Transform(axis, fore) * HandContactRetarget.ForeLength;
                if (wrist.Y < 60 || wrist.LengthSquared() < 150 * 150) return default;
                var pole = elbow - wrist * (Vector3.Dot(wrist, elbow) / wrist.LengthSquared());
                if (pole.LengthSquared() < 45 * 45) return default;
                return new(shoulder, upper, fore, fore * q[i, h], wrist, Vector3.Normalize(pole));
            }
            static bool Near(Pose a, Pose b) => b.Pole != Vector3.Zero &&
                Vector3.DistanceSquared(a.Wrist, b.Wrist) < 25 * 25 &&
                MathF.Abs(Quaternion.Dot(a.Palm, b.Palm)) > .985f &&
                MathF.Abs(Quaternion.Dot(a.Shoulder, b.Shoulder)) > .995f;

            for (int i = 1; i + 1 < clip.TotalFrames; i++)
            {
                var before = Read(i - 1);
                if (before.Pole == Vector3.Zero) continue;
                int j = i;
                while (j < clip.TotalFrames && j - i < window)
                {
                    var mid = Read(j);
                    if (!Near(before, mid) || Vector3.Dot(before.Pole, mid.Pole) > -.65f) break;
                    j++;
                }
                if (j == i || j == clip.TotalFrames) continue;
                var after = Read(j);
                if (!Near(before, after) || Vector3.Dot(before.Pole, after.Pole) < .95f) continue;
                for (int k = i; k < j; k++)
                {
                    var mid = Read(k);
                    float t = (k - i + 1f) / (j - i + 1);
                    var pole = Vector3.Lerp(before.Pole, after.Pole, t);
                    var dir = Vector3.Normalize(mid.Wrist);
                    pole = Vector3.Normalize(pole - dir * Vector3.Dot(pole, dir));
                    // Keep both segment lengths and the original wrist. Only
                    // rotate the elbow around the shoulder-to-wrist line.
                    var elbow = Vector3.Transform(axis, mid.Upper) * HandContactRetarget.UpperLength;
                    var center = dir * Vector3.Dot(dir, elbow);
                    elbow = center + pole * Vector3.Distance(elbow, center);
                    var upper = Aim(Quaternion.Slerp(before.Upper, after.Upper, t), axis, Vector3.Normalize(elbow));
                    var fore = Aim(Quaternion.Slerp(before.Fore, after.Fore, t), axis, Vector3.Normalize(mid.Wrist - elbow));
                    q[k, u] = Quaternion.Normalize(Quaternion.Inverse(mid.Shoulder) * upper);
                    q[k, f] = Quaternion.Normalize(Quaternion.Inverse(upper) * fore);
                    q[k, h] = Quaternion.Normalize(Quaternion.Inverse(fore) * mid.Palm);
                    count++;
                }
                i = j;
            }
        }
        return count;
    }
}
