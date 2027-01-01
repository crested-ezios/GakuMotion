namespace GakuMotion.EditTrackTests;

using System.Numerics;
using System.Text.Json.Nodes;
using GakuMotion.TimebaseTests;
using GakuMotion.VmdImporter.Native;
using GakuMotion.VmdImporter.Native.Timebase;
using GakuMotion.VmdImporter.Output;
using GakuMotion.VmdImporter.Rig;
using GakuMotion.VmdImporter.Vmd;

internal static unsafe partial class Program
{
    private const float Rad = MathF.PI / 180;
    private static Quaternion X(float deg) => Quaternion.CreateFromAxisAngle(Vector3.UnitX, deg * Rad);
    private static Quaternion Y(float deg) => Quaternion.CreateFromAxisAngle(Vector3.UnitY, deg * Rad);
    private static Quaternion Z(float deg) => Quaternion.CreateFromAxisAngle(Vector3.UnitZ, deg * Rad);
    private static float Difference(Quaternion a, Quaternion b) =>
        MathF.Acos(Math.Clamp(MathF.Abs(Quaternion.Dot(Quaternion.Normalize(a), Quaternion.Normalize(b))), 0, 1)) * 2 / Rad;

    private static void RaisedElbows()
    {
        // Construct the MMD rotations by inverting the rig alignment. Both
        // arms lift as the separate twist channels cross opposite half-turns.
        var rig = new VirtualMMDRig(useSourceSkeleton: true);
        var map = FrameAlignment.BuildFrameAlignment(rig, new Dictionary<string, Quaternion>(), new Dictionary<string, Vector3>());
        var tracks = new List<(string, Func<int, Quaternion>, Func<int, Vector3>)>();
        foreach (int side in new[] { 0, 1 })
        {
            string prefix = side == 0 ? "左" : "右";
            Quaternion shoulder = side == 0 ? Quaternion.Identity : X(180);
            var arm = map[13 + side];
            var lower = map[15 + side];
            void Add(string name, Func<int, Quaternion> rotation) =>
                tracks.Add((prefix + name, i => {
                    var q = rotation(i);
                    var vmd = new Quaternion(-q.X, q.Y, -q.Z, q.W);
                    return i % 2 == 0 ? vmd : -vmd;
                }, _ => Vector3.Zero));
            Add("腕", i => shoulder * Z(-65 - i) * Quaternion.Inverse(arm));
            Add("腕捩", i => arm * X((side == 0 ? 1 : -1) * (170 + i)) * Quaternion.Inverse(arm));
            Add("ひじ", _ => arm * Y(106) * X(-9) * Quaternion.Inverse(lower));
            Add("手首", i => Z(i * .4f));
        }
        string dir = Path.Combine(_root, "raised-arms");
        string source = Fixtures.WriteSyntheticVmd(dir, 21, tracks.ToArray());
        using var input = File.OpenRead(source);
        var evaluator = new SourceEvaluator();
        var original = GkClipEncoder.FromEvaluationResult(evaluator.Evaluate(VmdReader.Parse(input), fps: 30),
            GakumasBoneProfile.Default, evaluator.Rig);
        foreach (int fps in new[] { 30, 60, 120 })
        {
            var r = RunRequest(new JsonObject {
                ["motion_vmd"] = source, ["motions_root"] = Path.Combine(dir, "library"),
                ["title"] = "Elbows " + fps, ["source_fps"] = 30, ["fps"] = fps
            });
            Require(r.Ok, r.Error);
            var clip = GkClipDecoder.Decode(File.ReadAllBytes(Path.Combine(r.Directory, "motion.gkclip")));
            var raw = ClipTimebase.Retime(original, 30, fps);
            Require(clip.Fps == fps && clip.TotalFrames == raw.TotalFrames, "output sample grid changed");
            float worstWrist = 0, worstStep = 0, worstPlane = 0;
            foreach (int side in new[] { 0, 1 })
            {
                int At(GkClipData c, int id) => c.Bones.FindIndex(b => b.HumanoidId == id + side);
                var q = clip.BoneDeltas;
                int u = At(clip, 13), f = At(clip, 15), h = At(clip, 17);
                int ru = At(raw, 13), rf = At(raw, 15), rh = At(raw, 17);
                for (int i = 0; i < clip.TotalFrames; i++)
                {
                    var a = q[i,u];
                    var b = a * q[i,f];
                    var a0 = raw.BoneDeltas[i,ru];
                    var b0 = a0 * raw.BoneDeltas[i,rf];
                    Vector3 Elbow(Quaternion upper) => Vector3.Transform(Vector3.UnitX, upper) * HandContactRetarget.UpperLength;
                    Vector3 Wrist(Quaternion upper, Quaternion fore) =>
                        Elbow(upper) + Vector3.Transform(Vector3.UnitX, fore) * HandContactRetarget.ForeLength;
                    Require(Vector3.Distance(Elbow(a), Elbow(a0)) < .002f, "elbow moved");
                    worstWrist = Math.Max(worstWrist, Vector3.Distance(Wrist(a,b), Wrist(a0,b0)));
                    Require(Difference(b * q[i,h], b0 * raw.BoneDeltas[i,rh]) < .1f, "hand rotated");
                    var axis = Vector3.Transform(Vector3.UnitX, q[i,f]);
                    worstPlane = Math.Max(worstPlane, MathF.Abs(MathF.Atan2(axis.Y, -axis.Z)) / Rad);
                    if (i > 0) worstStep = Math.Max(worstStep, Difference(a, q[i-1,u]));
                }
            }
            Console.WriteLine($"Elbow {fps}fps: wrist drift {worstWrist:F6} mm, plane error {worstPlane:F4} deg, step {worstStep:F3} deg");
            Require(worstPlane < .01f && worstWrist < .002f && worstStep < 2, "reversed elbow or discontinuous roll");
        }
    }

    private static void ElbowFlips()
    {
        var q = new Quaternion[15, 8];
        var clip = new GkClipData(30) {
            TotalFrames = 15, BoneDeltas = q,
            Bones = Enumerable.Range(11, 8).Select(i => new GkClipBoneMeta((ushort)i, i.ToString())).ToList()
        };
        for (int i = 0; i < 15; i++)
        {
            q[i,0] = Quaternion.Identity;
            q[i,1] = X(180);
            foreach (int side in new[] { 0, 1 })
            {
                q[i,2+side] = Z(-90);
                q[i,4+side] = Y(70);
                q[i,6+side] = X(15);
            }
        }
        var original = (Quaternion[,])q.Clone();
        Require(ElbowRetarget.AlignHinges(clip) == 0 && ElbowRetarget.RepairFlips(clip) == 0, "ordinary lift changed");
        void Flip(int i, int side)
        {
            var upper = q[i,2+side];
            var fore = upper * q[i,4+side];
            var wrist = Vector3.Transform(Vector3.UnitX, upper) * HandContactRetarget.UpperLength +
                Vector3.Transform(Vector3.UnitX, fore) * HandContactRetarget.ForeLength;
            var rotate = Quaternion.CreateFromAxisAngle(Vector3.Normalize(wrist), MathF.PI);
            q[i,2+side] = rotate * upper;
            q[i,6+side] = Quaternion.Inverse(rotate * fore) * fore * q[i,6+side];
        }
        Flip(1,0); Flip(4,1); Flip(5,1);
        Flip(7,0); q[7,6] = Y(70); // deliberate palm movement
        for (int i = 9; i < 13; i++) Flip(i,0); // held pose
        var authored = (Quaternion[,])q.Clone();
        Require(ElbowRetarget.RepairFlips(clip) == 3, "unbounded or missed pole repair");
        for (int i = 0; i < 15; i++)
            for (int j = 0; j < 8; j++)
                Require(i == 7 || i >= 9 ? q[i,j] == authored[i,j] : Difference(q[i,j], original[i,j]) < .1f,
                    $"unexpected pole pose {i}/{j}");

        // The arm straightens across the branch cut, then bends again.
        for (int i = 0; i < 15; i++)
        {
            q[i,2] = Z(-90);
            q[i,4] = X(i < 7 ? 174 : -174) * Y(i is >= 5 and <= 9 ? 0 : 62);
            q[i,5] = Y(i % 2 == 0 ? 1 : -1);
        }
        Require(ElbowRetarget.AlignHinges(clip) == 15, "straight-arm noise triggered a correction");
        for (int i = 1; i < 15; i++)
            Require(Difference(q[i,2], q[i-1,2]) < 3, "undefined bend plane caused an axial snap");

        for (int i = 0; i < 15; i++)
        {
            q[i,4] = Y(20 - i * 3); // slight negative extension, no source twist
            q[i,5] = X(88) * Y(1);  // nearly straight for the whole take
        }
        Require(ElbowRetarget.AlignHinges(clip) == 0, "invented a half-turn in a straight arm");

        // A 106 degree hinge with a nearly reversed bend plane and small
        // trailing pronation. The solution must leave the whole forearm frame intact.
        for (int i = 0; i < 15; i++)
        {
            q[i,2] = Z(-88);
            q[i,4] = X(-171 + i * .1f) * Y(106) * X(-9);
        }
        Require(ElbowRetarget.AlignHinges(clip) == 15 && Difference(q[0,4], Y(106) * X(-9)) < .1f,
            "bend support lost flexion or consumed pronation");
    }
}
