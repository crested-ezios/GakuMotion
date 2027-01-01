namespace GakuMotion.VmdImporter.Native;

using System.Numerics;
using GakuMotion.VmdImporter.Output;
using GakuMotion.VmdImporter.Rig;
using GakuMotion.VmdImporter.Vmd;

/// <summary>
/// Recover lost fingertip contact after retargeting. Only the two local wrist
/// rotations may change. No translations, scale, finger edits or per-actor state.
/// </summary>
internal static class HandContactRetarget
{
    internal const float UpperLength = 206.213f, ForeLength = 201.980f; // mm
    internal readonly record struct Tips(Vector3 Index, Vector3 Middle, Vector3 Ring, Vector3 Little);

    internal readonly record struct Hand(Vector3 Wrist, Vector3 Thumb, Vector3 Index,
        Vector3 IndexBase, Vector3 IndexJoint, Vector3 ThumbJoint, Vector3 Middle,
        Vector3 Ring, Vector3 Little)
    {
        public float Reach => Vector3.Distance(Wrist, IndexBase) +
            Vector3.Distance(IndexBase, IndexJoint) + Vector3.Distance(IndexJoint, Index);

        public Tips? Ends { get; init; }

        // Conservative support plane of all non-thumb distal segments.
        // A curled ring finger may be closer than the opposed index pair.
        public float Support(Vector3 inward)
        {
            float Project(Vector3 a, Vector3 b, Vector3 c, Vector3 d) =>
                MathF.Max(MathF.Max(Vector3.Dot(inward, a), Vector3.Dot(inward, b)),
                          MathF.Max(Vector3.Dot(inward, c), Vector3.Dot(inward, d)));
            float joints = Project(Index, Middle, Ring, Little);
            return Ends is Tips p ? MathF.Max(joints, Project(p.Index, p.Middle, p.Ring, p.Little)) : joints;
        }
    }

    // Local offsets (mm) in the standard game humanoid frame used by
    // FrameAlignment. Measure in the parent bind frame, not along a world axis.
    // Right arm frames include Rx(180), so Y and Z in the palm also change sign.
    private readonly record struct Finger(Vector3 Base, float First, float Second);
    private static readonly Finger[] Fingers =
    [
        new(new(21.109f, 12.208f, -18.886f), 31.915f, 25.748f), // thumb
        new(new(72.151f, -8.409f, -18.328f), 27.252f, 14.314f),
        new(new(71.919f, -11.090f, -3.264f), 30.794f, 16.759f),
        new(new(69.231f, -8.560f, 10.765f), 27.792f, 16.703f),
        new(new(64.414f, -3.892f, 23.989f), 23.786f, 11.355f)
    ];

    private sealed class Side(int sign, int[] src, int[] dst)
    {
        public int Wrist => dst[3];

        // Slot order: shoulder, arm, forearm, wrist, then five triples.
        public static Side? Map(int sign, VmdMotion motion, SourceEvaluationResult source, GkClipData clip)
        {
            string prefix = sign < 0 ? "左" : "右";
            string[] keys = ["肩", "腕", "ひじ", "手首", "親指０", "親指１", "親指２",
                "人指１", "人指２", "人指３", "中指１", "中指２", "中指３",
                "薬指１", "薬指２", "薬指３", "小指１", "小指２", "小指３"];
            var src = new int[keys.Length];
            var dst = new int[keys.Length];
            var names = source.BoneNames.ToList();
            for (int j = 0; j < keys.Length; j++)
            {
                string name = prefix + keys[j];
                // The evaluator supplies a rest pose even for unkeyed fingers.
                if (j is >= 1 and <= 9 &&
                    (!motion.BoneKeyframes.TryGetValue(name, out var frames) || frames.Count == 0))
                    return null;
                int id = j < 4 ? 11 + j * 2 + (sign > 0 ? 1 : 0) : (sign < 0 ? 24 : 39) + j - 4;
                src[j] = names.IndexOf(name);
                dst[j] = clip.Bones.FindIndex(b => b.HumanoidId == id);
                if (src[j] < 0 || dst[j] < 0) return null;
            }
            return new Side(sign, src, dst);
        }

        public Hand Source(Vector3[,] points, int f) =>
            new(points[f,src[3]], points[f,src[6]], points[f,src[9]], points[f,src[7]],
                points[f,src[8]], points[f,src[5]], points[f,src[12]], points[f,src[15]], points[f,src[18]]);

        public Hand Target(Quaternion[,] q, int f, out Quaternion forearm)
        {
            // Both chains share the chest. Its position and rotation cancel.
            var p = new Vector3(sign * 15.532f, 0, 0);
            Quaternion parent = q[f, dst[0]];
            p += Vector3.Transform(Vector3.UnitX * (sign * 94.477f), parent);
            parent *= q[f, dst[1]];
            p += Vector3.Transform(Vector3.UnitX * (sign * UpperLength), parent);
            forearm = parent * q[f, dst[2]];
            p += Vector3.Transform(Vector3.UnitX * (sign * ForeLength), forearm);
            Quaternion palm = forearm * q[f, Wrist];
            Span<Vector3> digits = stackalloc Vector3[15];
            Span<Vector3> ends = stackalloc Vector3[5];
            for (int i = 0; i < Fingers.Length; ++i)
            {
                int j = 3 * i;
                var d = Fingers[i];
                var first = palm * q[f, dst[j+4]];
                var second = first * q[f, dst[j+5]];
                digits[j] = p + Vector3.Transform(sign * d.Base, palm);
                digits[j+1] = digits[j] + Vector3.Transform(Vector3.UnitX * (sign * d.First), first);
                digits[j+2] = digits[j+1] + Vector3.Transform(Vector3.UnitX * (sign * d.Second), second);
                // Approximate the untracked tip by the preceding phalanx length.
                ends[i] = digits[j+2] + Vector3.Transform(Vector3.UnitX * (sign * d.Second), second * q[f, dst[j+6]]);
            }
            return new Hand(p, digits[2], digits[5], digits[3], digits[4], digits[1], digits[8], digits[11], digits[14])
                { Ends = new Tips(ends[1], ends[2], ends[3], ends[4]) };
        }
    }

    private static float Ramp(float lo, float hi, float value)
    {
        float t = Math.Clamp((value - lo) / (hi - lo), 0, 1);
        return t * t * (3 - 2 * t);
    }

    private static float Facing(Hand hand, Vector3 inward)
    {
        float index = Vector3.Dot(Vector3.Normalize(hand.Index - hand.IndexJoint), inward);
        float thumb = Vector3.Dot(Vector3.Normalize(hand.Thumb - hand.ThumbJoint), inward);
        return Ramp(.16f, .44f, MathF.Min(index, thumb));
    }

    // Work in units of the wrist-to-index chain length. Opposed fingertips
    // can overlap at their ends in the source. A crossed palm, splayed fingers
    // or a deliberate opening are not evidence of lost contact.
    private static float Contact(Hand l, Hand r, out float sourceOpening, out float separation)
    {
        sourceOpening = separation = 0;
        float reach = .5f * (l.Reach + r.Reach);
        Vector3 across = r.Wrist - l.Wrist;
        float width = across.Length();
        if (!(reach > 1e-6f && width > .85f * reach)) return 0;
        across /= width;
        Vector3 thumb = (r.Thumb - l.Thumb) / reach;
        Vector3 index = (r.Index - l.Index) / reach;
        sourceOpening = Vector3.Dot(index, across);
        separation = index.Length();
        return Ramp(.85f, 1.06f, width / reach) *
            Ramp(-.26f, -.17f, sourceOpening) * Ramp(0, .06f, Vector3.Dot(thumb, across)) *
            Ramp(.36f, .24f, separation) * Ramp(.34f, .23f, thumb.Length()) *
            Facing(l, across) * Facing(r, -across);
    }

    // Project the two wrist velocities onto a soft constraint preserving
    // relative thumb position. Solve (B B^T + damping I) x = B v in 3D,
    // where B maps wrist angular velocities to relative thumb displacement.
    private static Vector3 ThumbConstraint(Vector3 l, Vector3 r, Vector3 rhs)
    {
        float d = l.LengthSquared() + r.LengthSquared() + .01f;
        Vector3 Column(Vector3 v) => d*v - Vector3.Dot(l,v)*l - Vector3.Dot(r,v)*r;
        var x = Column(Vector3.UnitX);
        var y = Column(Vector3.UnitY);
        var z = Column(Vector3.UnitZ);
        var yz = Vector3.Cross(y, z);
        return new Vector3(Vector3.Dot(rhs, yz), Vector3.Dot(rhs, Vector3.Cross(z, x)),
            Vector3.Dot(rhs, Vector3.Cross(x, y))) / Vector3.Dot(x, yz);
    }

    private static Quaternion Rotation(Vector3 v)
    {
        float angle = v.Length();
        return angle > 1e-7f ? Quaternion.CreateFromAxisAngle(v / angle, angle) : Quaternion.Identity;
    }

    internal static (Vector3 Left, Vector3 Right) Solve(Hand sourceLeft, Hand sourceRight, Hand left, Hand right)
    {
        float weight = Contact(sourceLeft, sourceRight, out float opening, out float separation);
        if (!(weight > 0)) return default;
        float reach = .5f * (left.Reach + right.Reach);
        var axis = right.Wrist - left.Wrist;
        if (!(reach > 1e-6f && axis.Length() > .85f * reach)) return default;
        axis = Vector3.Normalize(axis);
        Vector3 gap = (right.Index - left.Index) / reach;
        float length = gap.Length();
        // Leave room for the pads beyond the distal joints. Never drive a
        // fitted or interleaved pair apart, or close more than the lost span.
        float goal = MathF.Max(.09f, opening);
        float loss = Vector3.Dot(gap, axis) - goal;
        // A narrow projection can just be a depth offset. For non-crossed
        // fingers, never close past the source's normalized 3D separation.
        // Once tips overlap, a longer segment can mean MORE contact. Blend
        // smoothly back to the pad clearance across that signed interval.
        float minimum = MathF.Max(goal, separation * Ramp(-.09f, 0, opening));
        if (!(loss > 1e-5f && length > minimum + 1e-5f && length < .48f)) return default;
        weight *= Facing(left, axis) * Facing(right, -axis) * Ramp(.80f, .94f, Vector3.Dot(gap/length,axis)) *
            Ramp(.48f, .34f, length) * Ramp(.33f, .23f, Vector3.Distance(left.Thumb,right.Thumb)/reach);
        if (!(weight > 0)) return default;

        var tl = (left.Thumb-left.Wrist)/reach;
        var tr = (right.Thumb-right.Wrist)/reach;
        var direction = gap/length;
        var gl = Vector3.Cross((left.Index-left.Wrist)/reach, direction);
        var gr = Vector3.Cross((right.Index-right.Wrist)/reach, -direction);
        var x = ThumbConstraint(tl, tr, Vector3.Cross(gl,tl) - Vector3.Cross(gr,tr));
        var wl = gl - Vector3.Cross(tl,x);
        var wr = gr + Vector3.Cross(tr,x);
        float gain = Vector3.Dot(wl,gl) + Vector3.Dot(wr,gr);
        if (!(gain > 1e-5f)) return default;
        float scale = weight * MathF.Min(MathF.Min(length - minimum, 1.15f * loss) / (gain + .016f),
            (MathF.PI / 20) / MathF.Max(wl.Length(),wr.Length()));

        // Back off when another fingertip would be crowded. The check may
        // only reduce this correction; it never creates a separating motion.
        bool Safe(float factor)
        {
            var ql = Rotation(factor*wl);
            var qr = Rotation(factor*wr);
            if (left.Ends.HasValue && right.Ends.HasValue)
            {
                float Extent(Hand h, Quaternion q, Vector3 inward)
                {
                    var local = Vector3.Transform(inward, Quaternion.Conjugate(q));
                    return h.Support(local) - Vector3.Dot(h.Wrist, local);
                }
                float space = Vector3.Distance(left.Wrist, right.Wrist) -
                    Extent(left,ql,axis) - Extent(right,qr,-axis);
                if (!(space >= .115f * reach)) return false;
            }
            Vector3 After(Vector3 a, Vector3 b) =>
                (right.Wrist + Vector3.Transform(b-right.Wrist,qr) -
                (left.Wrist + Vector3.Transform(a-left.Wrist,ql))) / reach;
            var newGap = After(left.Index,right.Index);
            float distance = newGap.Length();
            if (!(distance < length && distance >= minimum && Vector3.Dot(newGap,axis) >= .065f)) return false;
            var dt = After(left.Thumb,right.Thumb) - (right.Thumb-left.Thumb)/reach;
            if (!(dt.Length() <= .023f)) return false;
            bool Clear(Vector3 a, Vector3 b) =>
                After(a,b).Length() >= MathF.Min(.12f, Vector3.Distance(a,b)/reach);
            return Clear(left.Middle,right.Middle) && Clear(left.Ring,right.Ring) && Clear(left.Little,right.Little);
        }
        if (!Safe(scale))
        {
            float low = 0, high = scale;
            for (int j = 0; j < 8; ++j)
            {
                float mid = .5f * (low + high);
                if (Safe(mid)) low = mid; else high = mid;
            }
            scale = low;
        }
        return (wl * scale, wr * scale);
    }

    internal static int Apply(VmdMotion motion, SourceEvaluationResult source, GkClipData clip)
    {
        int count = source.TotalFrames;
        if (count < 3 || clip.TotalFrames != count || !(source.Fps > 0)) return 0;
        var left = Side.Map(-1, motion, source, clip);
        var right = Side.Map(1, motion, source, clip);
        if (left == null || right == null) return 0;

        var q = clip.BoneDeltas;
        var turns = new (Vector3 Left, Vector3 Right)[count];
        for (int f = 0; f < count; ++f)
        {
            var a = left.Source(source.DensePositions, f);
            var b = right.Source(source.DensePositions, f);
            if (!(Contact(a,b,out _,out _) > 0)) continue;
            var l = left.Target(q, f, out var lf);
            var r = right.Target(q, f, out var rf);
            var (u,v) = Solve(a,b,l,r);
            turns[f] = (Vector3.Transform(u, Quaternion.Inverse(lf)),
                        Vector3.Transform(v, Quaternion.Inverse(rf)));
        }

        // Keep a zero correction exactly zero. Fade into and out of sustained
        // contact in seconds, without spreading it into neighbouring gestures.
        int changed = 0;
        int radius = (int)Math.Clamp(MathF.Round(.15f * source.Fps), 2, 32);
        for (int f = 0; f < count; ++f)
        {
            var (u,v) = turns[f];
            float size = u.LengthSquared() + v.LengthSquared();
            if (!(size > 1e-12f)) continue;
            // At an endpoint only one neighbour exists. Require a second
            // real supporting frame there too, without fading a sustained hold.
            float Agreement(int i) => Vector3.Dot(turns[i].Left,u) + Vector3.Dot(turns[i].Right,v);
            if ((f == 0 && !(Agreement(2) > 0)) ||
                (f == count - 1 && !(Agreement(count - 3) > 0))) continue;
            float fade = 1;
            for (int j = 1; j <= radius; j++)
            {
                float Coherent(int i) => i < 0 || i >= count ? 1 : Math.Clamp(Agreement(i) / size, 0, 1);
                float support = MathF.Min(Coherent(f-j), Coherent(f+j));
                fade = MathF.Min(fade, support + (1-support)*Ramp(0,radius,j-1));
                if (fade <= 0) break;
            }
            if (!(fade > 0)) continue;
            q[f,left.Wrist] = Quaternion.Normalize(Rotation(u * fade) * q[f,left.Wrist]);
            q[f,right.Wrist] = Quaternion.Normalize(Rotation(v * fade) * q[f,right.Wrist]);
            changed++;
        }
        return changed;
    }
}
