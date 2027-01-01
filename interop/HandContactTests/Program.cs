using System.Numerics;
using GakuMotion.VmdImporter.Native;
using GakuMotion.VmdImporter.Output;
using GakuMotion.VmdImporter.Rig;
using GakuMotion.VmdImporter.Vmd;
using Hand = GakuMotion.VmdImporter.Native.HandContactRetarget.Hand;

int checks = 0;
void Check(bool condition, string message)
{
    if (!condition) throw new Exception(message);
    checks++;
    Console.WriteLine("PASS: " + message);
}

// Opposed distal links. The wrist-to-index path is approximately one unit.
// Only the index contact is lost on the second rig. The thumb is already close.
static Hand Pose(float side, float indexGap, float thumbGap = 0.16f)
{
    float tip = indexGap * 0.5f;
    Vector3 Point(float x, float y, float z) => new(side * x, y, z);
    return new Hand(
        Wrist: Point(0.68f, 0, 0),
        Thumb: Point(thumbGap * 0.5f, 0.035f, 0.08f),
        Index: Point(tip, 0.69f, 0.03f),
        IndexBase: Point(tip + 0.36f, 0.55f, 0.01f),
        IndexJoint: Point(tip + 0.16f, 0.69f, 0.03f),
        ThumbJoint: Point(thumbGap * 0.5f + 0.20f, 0.035f, 0.08f),
        Middle: Point(0.31f, 0.46f, -0.11f),
        Ring: Point(0.36f, 0.39f, -0.17f),
        Little: Point(0.42f, 0.31f, -0.21f));
}

static Hand Map(Hand h, Func<Vector3, Vector3> point) =>
    new(point(h.Wrist), point(h.Thumb), point(h.Index), point(h.IndexBase),
        point(h.IndexJoint), point(h.ThumbJoint), point(h.Middle), point(h.Ring), point(h.Little));

static Hand RotateAtWrist(Hand h, Vector3 rotation)
{
    float angle = rotation.Length();
    if (angle == 0) return h;
    var q = Quaternion.CreateFromAxisAngle(rotation / angle, angle);
    return Map(h, p => h.Wrist + Vector3.Transform(p - h.Wrist, q));
}

static bool Rigid(Hand before, Hand after)
{
    static Vector3[] Points(Hand h) =>
        [h.Wrist, h.Thumb, h.Index, h.IndexBase, h.IndexJoint, h.ThumbJoint, h.Middle, h.Ring, h.Little];
    var a = Points(before);
    var b = Points(after);
    for (int i = 0; i < a.Length; i++)
        for (int j = 0; j < i; j++)
            if (!(MathF.Abs(Vector3.Distance(a[i], a[j]) - Vector3.Distance(b[i], b[j])) < 1e-5f))
                return false;
    return before.Wrist == after.Wrist;
}

static bool Close(Vector3 a, Vector3 b) => Vector3.Distance(a, b) < 2e-4f;
static bool Unchanged((Vector3 Left, Vector3 Right) r) => r.Left == Vector3.Zero && r.Right == Vector3.Zero;

var sourceLeft = Pose(-1, 0.11f);
var sourceRight = Pose(1, 0.11f);
var left = Pose(-1, 0.27f);
var right = Pose(1, 0.27f);
var correction = HandContactRetarget.Solve(sourceLeft, sourceRight, left, right);
const float limit = 9 * MathF.PI / 180 + 1e-6f;
Check(correction.Left.Length() <= limit && correction.Right.Length() <= limit,
    "each wrist stays within nine degrees");
var movedLeft = RotateAtWrist(left, correction.Left);
var movedRight = RotateAtWrist(right, correction.Right);
Check(Vector3.Distance(movedLeft.Index, movedRight.Index) < Vector3.Distance(left.Index, right.Index) - 0.001f &&
      movedLeft.Index.X < movedRight.Index.X, "the lost index contact improves without crossing");
Check(Vector3.Distance(movedRight.Thumb - movedLeft.Thumb, right.Thumb - left.Thumb) <= 0.023f * left.Reach &&
      movedLeft.Thumb.X < movedRight.Thumb.X, "the original thumb separation vector stays within tolerance");
Check(Rigid(left, movedLeft) && Rigid(right, movedRight),
    "the two corrections can be applied rigidly around the original wrist pivots");

var swapped = HandContactRetarget.Solve(sourceRight, sourceLeft, right, left);
Check(Close(swapped.Left, correction.Right) && Close(swapped.Right, correction.Left),
    "exchanging the hands exchanges their corrections");

var rotation = Quaternion.CreateFromYawPitchRoll(1.2f, -0.7f, 0.9f);
var translation = new Vector3(1.3f, -0.45f, 0.78f);
Hand Transform(Hand h, float scale) => Map(h, p => Vector3.Transform(p * scale, rotation) + translation);
var transformed = HandContactRetarget.Solve(
    Transform(sourceLeft, 4.5f), Transform(sourceRight, 4.5f),
    Transform(left, 0.125f), Transform(right, 0.125f));
Check(Close(transformed.Left, Vector3.Transform(correction.Left, rotation)) &&
      Close(transformed.Right, Vector3.Transform(correction.Right, rotation)),
    "a rigid scene transform and independent source and target units preserve the wrist rotations");

Check(Unchanged(HandContactRetarget.Solve(sourceLeft, sourceRight, sourceLeft, sourceRight)),
    "an already matched gesture stays untouched");
// Equal openings can be much smaller than the 3D distance between the joints.
// Changing units must not turn roundoff in the opening into a wrist rotation.
static Hand InDepth(Hand h, float depth) => h with
{
    Index = h.Index + depth * Vector3.UnitZ,
    IndexJoint = h.IndexJoint + depth * Vector3.UnitZ
};
var near = InDepth(sourceLeft, -0.07f);
var far = InDepth(sourceRight, 0.07f);
Check(Unchanged(HandContactRetarget.Solve(near, far,
    Map(near, p => p * 0.125f + translation), Map(far, p => p * 0.125f + translation))),
    "an oblique matched contact stays unchanged after rescaling and translation");
static Hand RollSource(Hand h, float degrees)
{
    Vector3 axis = Vector3.Normalize(h.Thumb - h.Wrist);
    return RotateAtWrist(h, axis * (degrees * MathF.PI / 180));
}
static float Separation(Hand a, Hand b) => 2 * Vector3.Distance(a.Index,b.Index) / (a.Reach+b.Reach);
var rolledLeft = RollSource(sourceLeft, 12);
var rolledRight = RollSource(sourceRight, 12);
Check(Separation(rolledLeft, rolledRight) > Separation(left, right) &&
      Unchanged(HandContactRetarget.Solve(rolledLeft, rolledRight, left, right)),
    "a smaller wrist-axis projection alone cannot tighten a closer target");
var tiltLeft = RollSource(sourceLeft, 10);
var tiltRight = RollSource(sourceRight, 10);
var tiltTurn = HandContactRetarget.Solve(tiltLeft, tiltRight, left, right);
float tiltGap = Separation(RotateAtWrist(left, tiltTurn.Left), RotateAtWrist(right, tiltTurn.Right));
Check(tiltGap >= Separation(tiltLeft, tiltRight) - 1e-6f && tiltGap < Separation(left, right),
    "when an oblique contact does need correction its normalized 3D span is a lower bound");
var overlapLeft = InDepth(Pose(-1, -.14f), -.07f);
var overlapRight = InDepth(Pose(1, -.14f), .07f);
Check(!Unchanged(HandContactRetarget.Solve(overlapLeft, overlapRight, left, right)),
    "a shallow intentional fingertip overlap still restores lost contact");
Check(Unchanged(HandContactRetarget.Solve(Map(sourceLeft, p => p - Vector3.UnitX),
    Map(sourceRight, p => p + Vector3.UnitX), left, right)), "separated source hands do not attract");
Check(Unchanged(HandContactRetarget.Solve(Pose(-1, -0.10f, -0.08f), Pose(1, -0.10f, -0.08f), left, right)),
    "source index and thumb crossings together do not trigger a correction");
Check(Unchanged(HandContactRetarget.Solve(Pose(-1, -0.32f), Pose(1, -0.32f), left, right)),
    "an authored deep index crossing survives retargeting");
Check(Unchanged(HandContactRetarget.Solve(sourceLeft, sourceRight, Pose(-1, -0.05f), Pose(1, -0.05f))),
    "already interleaved target fingers are never driven apart");
Check(Unchanged(HandContactRetarget.Solve(sourceLeft, sourceRight,
    left with { IndexJoint = left.Index }, right)), "a zero-length distal link is rejected");
Check(Unchanged(HandContactRetarget.Solve(sourceLeft with { IndexJoint = sourceLeft.Index + Vector3.UnitX * 0.16f },
    sourceRight, left, right)), "parallel index fingers are not mistaken for opposed contact");
Check(Unchanged(HandContactRetarget.Solve(default, default, left, right)) &&
      Unchanged(HandContactRetarget.Solve(sourceLeft, sourceRight, default, default)),
    "collapsed source and target chains produce no correction");

var crowdedLeft = left with { Middle = new Vector3(-0.04f, 0.46f, -0.11f) };
var crowdedRight = right with { Middle = new Vector3(0.04f, 0.46f, -0.11f) };
var guarded = HandContactRetarget.Solve(sourceLeft, sourceRight, crowdedLeft, crowdedRight);
Check(Vector3.Distance(RotateAtWrist(crowdedLeft, guarded.Left).Middle,
    RotateAtWrist(crowdedRight, guarded.Right).Middle) >= 0.08f - 1e-5f,
    "recovering the index contact cannot crowd an already close middle-finger pair");

// Feed Apply synthetic evaluated positions and local target rotations. The
// straight arms put the wrists about 160 mm apart in the standard target rig.
static int ApplyGesture(int count, int start, int end, bool missingTrack = false, bool straightTips = false)
{
    var bones = GakumasBoneProfile.Default.Bones;
    var names = bones.Select(b => b.VmdName).ToArray();
    var tracks = new Dictionary<string, IReadOnlyList<BoneKeyframe>>();
    var curve = new BezierControlPoints(0, 0, 1, 1);
    foreach (string name in names)
        tracks[name] = [new BoneKeyframe(name, 0, Vector3.Zero, Quaternion.Identity, curve, curve, curve, curve)];
    if (missingTrack) tracks.Remove("右人指２");
    var motion = new VmdMotion { MaxFrame = (uint)(count - 1), BoneKeyframes = tracks };
    var points = new Vector3[count, bones.Count];
    var source = new SourceEvaluationResult { TotalFrames = count, BoneNames = names, DensePositions = points };
    var q = new Quaternion[count, bones.Count];
    var clip = new GkClipData(30)
    {
        Bones = bones.Select(b => new GkClipBoneMeta((ushort)b.HumanoidId, b.Name)).ToList(),
        TotalFrames = count, BoneDeltas = q
    };
    int Slot(int id) => clip.Bones.FindIndex(b => b.HumanoidId == id);
    static Quaternion Z(float angle) => Quaternion.CreateFromAxisAngle(Vector3.UnitZ, angle);
    for (int f = 0; f < count; f++)
    {
        for (int i = 0; i < bones.Count; i++) q[f, i] = Quaternion.Identity;
        foreach (int side in new[] { -1, 1 })
        {
            int arm = side < 0 ? 13 : 14;
            int finger = side < 0 ? 24 : 39;
            Hand h = Pose(side, 0.11f);
            if (f < start || f > end) h = Map(h, p => p + side * Vector3.UnitX);
            points[f, Slot(arm + 4)] = h.Wrist;
            points[f, Slot(finger + 1)] = h.ThumbJoint;
            points[f, Slot(finger + 2)] = h.Thumb;
            points[f, Slot(finger + 3)] = h.IndexBase;
            points[f, Slot(finger + 4)] = h.IndexJoint;
            points[f, Slot(finger + 5)] = h.Index;
            points[f, Slot(finger + 8)] = h.Middle;
            points[f, Slot(finger + 11)] = h.Ring;
            points[f, Slot(finger + 14)] = h.Little;

            var upper = Z(-side * 1.6444f);
            var palm = Quaternion.CreateFromAxisAngle(side < 0 ? Vector3.UnitY : Vector3.UnitZ, MathF.PI);
            q[f, Slot(arm)] = upper;
            q[f, Slot(arm + 4)] = Quaternion.Inverse(upper) * palm;
            // Bend the thumb and index back toward one another, curling the
            // remaining three fingers away from the contact region.
            var thumb = Z(-side * 0.38f) * palm;
            var index = Z(side * 0.63f);
            q[f, Slot(finger)] = Quaternion.Inverse(palm) * thumb;
            q[f, Slot(finger + 1)] = Quaternion.Inverse(thumb) * palm;
            q[f, Slot(finger + 3)] = Quaternion.Inverse(palm) * index;
            q[f, Slot(finger + 4)] = Quaternion.Inverse(index) * palm;
            // Extended final phalanges would already fill the space between
            // the distal joints. Curled tips leave room for the wrist solve.
            if (!straightTips) q[f, Slot(finger + 5)] = Z(side * 1.42f);
            for (int j = 6; j <= 12; j += 3) q[f, Slot(finger + j)] = Quaternion.Inverse(palm);
        }
    }

    var original = (Quaternion[,])q.Clone();
    int reported = HandContactRetarget.Apply(motion, source, clip);
    int actual = 0;
    for (int f = 0; f < count; f++)
    {
        int wrists = 0;
        for (int i = 0; i < bones.Count; i++)
        {
            var value = clip.BoneDeltas[f, i];
            if (value == original[f, i]) continue;
            if (bones[i].HumanoidId is not (17 or 18) || f < start || f > end ||
                !(MathF.Abs(value.LengthSquared() - 1) < 1e-5f))
                throw new Exception($"Unexpected change at frame {f}, bone {bones[i].Name}");
            wrists++;
        }
        if (wrists == 1) throw new Exception($"Only one wrist changed at frame {f}");
        if (wrists == 2) actual++;
    }
    if (reported != actual) throw new Exception($"Reported {reported} changed frames, observed {actual}");
    return actual;
}

Check(ApplyGesture(12, 2, 9) > 0, "sustained contact edits only wrist rotations inside the contact window");
Check(ApplyGesture(12, 2, 9, straightTips: true) == 0, "opposed extended tips already occupy the gap");
Check(ApplyGesture(12, 5, 5) == 0, "an isolated contact frame leaves all tracks unchanged");
Check(ApplyGesture(12, 0, 1) == 0 && ApplyGesture(12, 5, 6) == 0 && ApplyGesture(12, 10, 11) == 0,
    "two contact frames never trigger a one-frame snap at either clip boundary");
Check(ApplyGesture(12, 0, 11) == 12, "sustained contact remains stable at both clip boundaries");
Check(ApplyGesture(2, 0, 1) == 0, "a two-frame clip stays unchanged");
Check(ApplyGesture(12, 2, 9, missingTrack: true) == 0,
    "a missing authored finger track is not inferred from the evaluator's dense rest pose");
Console.WriteLine($"Hand contact: {checks} checks passed");
