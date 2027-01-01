namespace GakuMotion.VmdImporter.Native;

using System.Buffers.Binary;
using System.Diagnostics;
using System.Text.Json;
using System.Text.Json.Nodes;
using GakuMotion.VmdImporter.Output;

internal static partial class ImportPipeline
{
    private static ImportOutcome RunRebakeLibrary(ImportRequest request, ImportLog log)
    {
        var timer = Stopwatch.StartNew();
        var timing = new ImportTiming();
        int succeeded = 0, failed = 0;
        try
        {
            string library = Path.TrimEndingDirectorySeparator(Path.GetFullPath(request.MotionsRoot));
            if (!Directory.Exists(library))
                throw new InvalidDataException("动作库目录不存在");
            RejectRebakeLinks(library);
            if (!string.IsNullOrWhiteSpace(request.TransactionRoot))
                RejectRebakeLinks(Path.GetFullPath(request.TransactionRoot));
            string transactionParent = TransactionParent(request.TransactionRoot, library);
            RejectRebakeLinks(transactionParent);
            string[] tracks = Directory.GetDirectories(library);
            Array.Sort(tracks, StringComparer.OrdinalIgnoreCase);
            log.Progress(0, "REBAKE", "正在检查动作库");

            for (int i = 0; i < tracks.Length; i++)
            {
                string track = tracks[i];
                string name = SafeRebakeTrackName(Path.GetFileName(track));
                if (name.Equals(".gakumotion-trash", StringComparison.OrdinalIgnoreCase)) continue;
                try
                {
                    RejectRebakeLinks(track);
                    if (!HasMotionInDir(track)) continue;
                    log.Progress((int)(99L * i / tracks.Length), "REBAKE", $"正在重烘焙 {i + 1}/{tracks.Length}：{name}");
                    RebakeLibraryTrack(track, transactionParent, log, ref name);
                    succeeded++;
                    log.Line($"重烘焙成功：{name}");
                }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException or
                    ImportStepException or JsonException or ArgumentException or FormatException or InvalidOperationException or OverflowException)
                {
                    failed++;
                    log.Line("@REBAKE_FAILED:" + name);
                    log.Line($"重烘焙失败：{name}：{ex.Message}");
                }
            }
            timing.TotalMs = timer.Elapsed.TotalMilliseconds;
            string summary = $"重烘焙完成：成功 {succeeded}，失败 {failed}";
            log.Progress(100, "REBAKE", summary);
            if (succeeded == 0 && failed > 0)
                return new ImportOutcome { Ok = false, ErrorCode = "rebake_library_failed", Error = summary, Timing = timing };
            return new ImportOutcome { Ok = true, Directory = library, Timing = timing };
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException)
        {
            timing.TotalMs = timer.Elapsed.TotalMilliseconds;
            string summary = $"重烘焙中止：成功 {succeeded}，失败 {failed}。{ex.Message}";
            log.Progress(100, "REBAKE", summary);
            return new ImportOutcome { Ok = false, ErrorCode = "rebake_library_failed", Error = summary, Timing = timing };
        }
    }

    private static string SafeRebakeTrackName(string name) =>
        name.Replace('\r', ' ').Replace('\n', ' ').Trim();

    private static void RejectRebakeLinks(string path)
    {
        for (DirectoryInfo? dir = new(path); dir != null; dir = dir.Parent)
        {
            try
            {
                if ((File.GetAttributes(dir.FullName) & FileAttributes.ReparsePoint) != 0)
                    throw new InvalidDataException("路径含有链接或重解析点");
            }
            catch (FileNotFoundException) { }
            catch (DirectoryNotFoundException) { }
        }
    }

    private static void RebakeLibraryTrack(string target, string transactionParent, ImportLog log, ref string displayName)
    {
        string work = Path.Combine(transactionParent, "gkmotion-cs-edit-" + Guid.NewGuid().ToString("N"));
        string stage = Path.Combine(work, "track");
        string backup = Path.Combine(work, "original");
        try
        {
            IReadOnlyList<EditTreeEntry> original = CaptureEditSignature(target);
            WriteTransaction(work, "edit", target, "staging");
            CopyEditTree(target, stage);
            EnsureEditUnchanged(target, original);
            EnsureEditUnchanged(stage, original);

            JsonObject info = ReadEditInfo(Path.Combine(stage, "info.json"));
            string title = SafeRebakeTrackName(ReadJsonString(info, "title"));
            if (!string.IsNullOrEmpty(title)) displayName = title;
            string? existingAudio = AudioProbe.FindExistingAudioFile(stage, info);
            List<string> slots = GetLibraryRebakeSlots(stage, info);
            Dictionary<int, JsonObject> slotInfo = GetLibraryRebakeMetadata(info, slots.Count);
            bool changed = false;
            for (int i = 0; i < slots.Count; i++)
            {
                slotInfo.TryGetValue(i + 1, out JsonObject? metadata);
                changed |= RebakeLibrarySlot(slots[i], i + 1, metadata, info, existingAudio, log);
            }
            if (!changed) return;

            WriteTransaction(work, "edit", target, "publish_pending");
            PublishEditedTrack(stage, target, backup, original);
            try { WriteTransaction(work, "edit", target, "committed"); }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                log.Line("项目已重烘焙，事务状态记录失败：" + ex.Message);
                return;
            }
            try { Directory.Delete(backup, recursive: true); }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            { log.Line("项目已重烘焙，旧副本暂未清理：" + ex.Message); }
        }
        finally
        {
            if (Directory.Exists(backup)) log.Line("原项目恢复备份保留在：" + backup);
            else if (Directory.Exists(work)) TryDelete(work);
        }
    }

    private static List<string> GetLibraryRebakeSlots(string stage, JsonObject info)
    {
        var extras = new SortedDictionary<int, string>();
        string positions = Path.Combine(stage, "positions");
        if (Directory.Exists(positions))
        {
            foreach (string entry in Directory.EnumerateDirectories(positions))
            {
                string name = Path.GetFileName(entry);
                if (!name.StartsWith("slot_", StringComparison.OrdinalIgnoreCase)) continue;
                if (!int.TryParse(name.AsSpan(5), out int index) || index < 2 ||
                    !extras.TryAdd(index, entry))
                    throw new InvalidDataException("站位目录编号异常");
            }
        }
        var result = new List<string> { stage };
        foreach (var pair in extras)
        {
            if (pair.Key != result.Count + 1)
                throw new InvalidDataException("站位编号有缺口");
            result.Add(pair.Value);
        }
        if ((info.ContainsKey("position_count") && ReadJsonInt(info, "position_count") != result.Count) ||
            (ReadJsonBool(info, "is_group") && result.Count < 2))
            throw new InvalidDataException("站位目录与项目记录不一致");
        return result;
    }

    private static Dictionary<int, JsonObject> GetLibraryRebakeMetadata(JsonObject info, int slotCount)
    {
        var result = new Dictionary<int, JsonObject>();
        if (info["positions"] is JsonArray positions)
        {
            for (int i = 0; i < positions.Count; i++)
            {
                if (positions[i] is not JsonObject slot)
                    throw new InvalidDataException("站位记录格式无效");
                int index = ReadJsonInt(slot, "slot", i + 1);
                if (index < 1 || index > slotCount || !result.TryAdd(index, slot))
                    throw new InvalidDataException("站位记录编号异常");
            }
        }
        return result;
    }

    private static bool RebakeLibrarySlot(string directory, int index, JsonObject? slot, JsonObject info,
        string? existingAudio, ImportLog log)
    {
        string body = Path.Combine(directory, "source.vmd");
        if (!File.Exists(body))
            throw new InvalidDataException($"站位 {index} 缺少可读取的源动作 source.vmd");
        string clipPath = Path.Combine(directory, "motion.gkclip");
        if (!File.Exists(clipPath))
            throw new InvalidDataException($"站位 {index} 的旧动作格式无法保留原有轨道，请重新导入");
        if (File.Exists(Path.Combine(directory, TargetGeometryName)))
            throw new InvalidDataException($"站位 {index} 仍依赖目标腿部几何，请重新导入");

        byte[] bytes = File.ReadAllBytes(clipPath);
        int payload = RebakeBodyOffset(bytes);
        var old = DecodeEditableClip(bytes);

        float sourceFps = ReadJsonFloat(slot, "source_fps");
        if (sourceFps is not (25 or 30 or 60) && index == 1)
            sourceFps = ReadJsonFloat(info, "source_fps");
        bool rememberedSourceClock = sourceFps is 25 or 30 or 60;
        if (!rememberedSourceClock)
            sourceFps = old.Fps is 25 or 30 or 60 ? old.Fps : 0;

        BakedSlotResult Bake(float fps) => BakeSingleSlot(body, string.Empty, true, fps, old.Fps,
            string.Empty, existingAudio, log, static (_, _, _) => { }, 0, 100);
        var baked = Bake(sourceFps);
        if (!rememberedSourceClock && sourceFps > 0 && old.TotalFrames != baked.Clip.TotalFrames)
            baked = Bake(0);
        if (old.Fps != baked.Clip.Fps || old.TotalFrames != baked.Clip.TotalFrames)
            throw new InvalidDataException($"站位 {index} 重烘后的帧布局无法保留原有轨道");

        bool changed = CopyBodyTracks(index, bytes, payload, old, baked.ClipBytes, baked.Clip);
        if (changed) File.WriteAllBytes(clipPath, bytes);
        return changed;
    }

    private static GkClipData DecodeEditableClip(byte[] bytes)
    {
        if (!bytes.AsSpan().StartsWith("GKCLIP\0\0"u8))
            return GkClipDecoder.Decode(bytes);
        GkClipFormat.MagicBytes.CopyTo(bytes);
        try { return GkClipDecoder.Decode(bytes); }
        finally { "GKCLIP\0\0"u8.CopyTo(bytes); }
    }

    // Library rebakes take the body from the new clip. A face-only edit takes
    // it from the existing clip, even if the eye tracks change the frame stride.
    private static bool CopyBodyTracks(int index, Span<byte> destination, int payload, GkClipData old,
        ReadOnlySpan<byte> freshBytes, GkClipData source, bool requireSameBody = false)
    {
        int freshPayload = RebakeBodyOffset(freshBytes);
        var oldBody = GetRebakeBoneIndices(old);
        var freshBody = GetRebakeBoneIndices(source);
        if (requireSameBody && oldBody.Count != freshBody.Count)
            throw new InvalidDataException($"站位 {index} 身体骨表不一致，无法仅修改表情");
        var bones = new List<(int Old, int Fresh)>(oldBody.Count);
        foreach (var item in oldBody)
        {
            if (!freshBody.TryGetValue(item.Key, out int fresh))
                throw new InvalidDataException($"站位 {index} 新旧身体骨表不一致，请重新导入");
            bones.Add((item.Value, fresh));
        }
        if (!float.IsFinite(source.RootScale) || source.RootScale <= 0)
            throw new InvalidDataException($"站位 {index} 根运动比例无效");

        // Re-encoding the old clip would normalize its untouched eye quaternions.
        // Copy only the checked interleaved body records and root scale.
        bool changed = CopyRebakeBytes(destination.Slice(28, 4), freshBytes.Slice(28, 4));
        int oldStride = 12 + 16 * old.Bones.Count;
        int freshStride = 12 + 16 * source.Bones.Count;
        for (int frame = 0; frame < old.TotalFrames; frame++)
        {
            int to = payload + frame * oldStride;
            int from = freshPayload + frame * freshStride;
            changed |= CopyRebakeBytes(destination.Slice(to, 12), freshBytes.Slice(from, 12));
            foreach (var bone in bones)
                changed |= CopyRebakeBytes(destination.Slice(to + 12 + 16 * bone.Old, 16),
                    freshBytes.Slice(from + 12 + 16 * bone.Fresh, 16));
        }
        return changed;
    }

    private static Dictionary<(ushort Id, string Name, byte Flags), int> GetRebakeBoneIndices(GkClipData clip)
    {
        var result = new Dictionary<(ushort, string, byte), int>();
        for (int index = 0; index < clip.Bones.Count; index++)
        {
            var bone = clip.Bones[index];
            if (bone.HumanoidId is 21 or 22) continue;
            if (!result.TryAdd((bone.HumanoidId, bone.Name, bone.Flags), index))
                throw new InvalidDataException("身体骨表存在重复条目");
        }
        return result;
    }

    private static int RebakeBodyOffset(ReadOnlySpan<byte> data)
    {
        if (data.Length < GkClipFormat.BoneTableOffset ||
            (!data[..8].SequenceEqual(GkClipFormat.MagicBytes) && !data[..8].SequenceEqual("GKCLIP\0\0"u8)))
            throw new InvalidDataException("GKCLIP 文件头无效");
        uint version = BinaryPrimitives.ReadUInt32LittleEndian(data[8..]);
        if (version is < 1 or > 5) throw new InvalidDataException("不支持的旧 GKCLIP 版本");
        uint frames = BinaryPrimitives.ReadUInt32LittleEndian(data[16..]);
        uint bones = BinaryPrimitives.ReadUInt32LittleEndian(data[24..]);
        if (frames is 0 or > 1_000_000 || bones is 0 or > 256)
            throw new InvalidDataException("GKCLIP 动作尺寸无效");
        int offset = GkClipFormat.BoneTableOffset;
        for (int i = 0; i < bones; i++)
        {
            if (offset + 4 > data.Length) throw new InvalidDataException("GKCLIP 骨表截断");
            offset += 4 + data[offset + 2];
        }
        long tail = offset + frames * (12L + 16L * bones);
        if (tail > data.Length)
            throw new InvalidDataException("GKCLIP 身体轨截断");
        if (version <= 3 && tail == data.Length) return offset;
        if (tail == data.Length || data[(int)tail] > 1)
            throw new InvalidDataException("GKCLIP 镜头标记无效");
        long afterCamera = tail + 1 + (data[(int)tail] == 1 ? frames * 28L : 0L);
        if (afterCamera + (version >= 4 ? 4 : 0) > data.Length)
            throw new InvalidDataException("GKCLIP 附加轨道截断");
        return offset;
    }

    private static bool CopyRebakeBytes(Span<byte> destination, ReadOnlySpan<byte> source)
    {
        if (source.SequenceEqual(destination)) return false;
        source.CopyTo(destination);
        return true;
    }
}
