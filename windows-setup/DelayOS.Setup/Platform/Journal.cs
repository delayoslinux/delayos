// What the preparation has changed so far, saved after every step to
// %ProgramData%\DelayOS-Setup\state.json. Rollback (Preparer.Rollback) undoes exactly these steps in
// reverse order, also after a restart (--after-reboot) or a crash of the app.
using System;
using System.Collections.Generic;
using System.IO;
using System.Text.Json;
using DelayOS.Setup.Core;

namespace DelayOS.Setup.Platform;

public static class Steps
{
    public const string DiskInitialized = "disk-initialized";
    public const string CShrunk = "c-shrunk";
    public const string StagingCreated = "staging-created";
    public const string FilesCopied = "files-copied";
    public const string BitLockerSuspended = "bitlocker-suspended";
    public const string FastStartupChanged = "faststartup-changed";
    public const string BcdCreated = "bcd-created";
    public const string BootSequenceSet = "bootsequence-set";
    public const string TaskCreated = "task-created";
}

public sealed class Journal
{
    public int Version { get; set; } = 1;
    public string Status { get; set; } = "new";   // preparing | ready | failed | rolled-back | installed
    public List<string> Done { get; set; } = new();
    public InstallPlan? Plan { get; set; }
    public string IsoPath { get; set; } = "";
    public string StagingGuid { get; set; } = "";
    public int StagingNumber { get; set; }
    public string StagingLetter { get; set; } = "";
    public string DiskGptGuid { get; set; } = "";
    public string BcdGuid { get; set; } = "";
    public string BcdBackup { get; set; } = "";
    public bool BootFirst { get; set; }
    public int? HiberbootOld { get; set; }
    public string LastError { get; set; } = "";
    public DateTime Created { get; set; } = DateTime.UtcNow;

    public static string PathOf => System.IO.Path.Combine(Log.Dir, "state.json");
    static readonly JsonSerializerOptions Opt = new() { WriteIndented = true };

    public bool Has(string step) => Done.Contains(step);
    public void Mark(string step) { if (!Done.Contains(step)) Done.Add(step); Save(); Log.Write("단계 기록: " + step); }
    public void Unmark(string step) { Done.Remove(step); Save(); }

    public void Save()
    {
        Directory.CreateDirectory(Log.Dir);
        // On the disk before the step it describes goes on: after a power cut NTFS may keep the rename
        // but not the data (an empty state.json = no journal = the half-done preparation was forgotten).
        // The previous version stays as state.json.bak for that case.
        string tmp = PathOf + ".tmp";
        byte[] bytes = JsonSerializer.SerializeToUtf8Bytes(this, Opt);
        using (var fs = new FileStream(tmp, FileMode.Create, FileAccess.Write, FileShare.None))
        {
            fs.Write(bytes, 0, bytes.Length);
            fs.Flush(true);
        }
        if (File.Exists(PathOf))
        {
            try { File.Replace(tmp, PathOf, BakOf, true); }
            catch (IOException) { File.Move(tmp, PathOf, true); }
        }
        else File.Move(tmp, PathOf);
    }

    static string BakOf => PathOf + ".bak";

    static Journal? Read(string path)
    {
        try
        {
            if (!File.Exists(path)) return null;
            string s = File.ReadAllText(path).Trim('\0', ' ', '\r', '\n', '\t', '\uFEFF');
            return s.Length == 0 ? null : JsonSerializer.Deserialize<Journal>(s);
        }
        catch (Exception e) { Log.Error(System.IO.Path.GetFileName(path), e); return null; }
    }

    public static Journal? Load()
    {
        if (!File.Exists(PathOf)) return null;          // archived or never written: the backup is of an older run
        var j = Read(PathOf);
        if (j != null) return j;
        j = Read(BakOf);
        if (j != null) Log.Write("state.json을 읽을 수 없어 이전 기록(state.json.bak)을 씁니다");
        return j;
    }

    public static void Archive()
    {
        if (File.Exists(PathOf)) File.Move(PathOf, System.IO.Path.Combine(Log.Dir, $"state-{DateTime.Now:yyyyMMdd-HHmmss}.json"), true);
        try { File.Delete(BakOf); } catch (IOException) { }
    }
}
