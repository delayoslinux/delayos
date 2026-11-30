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
        string tmp = PathOf + ".tmp";
        File.WriteAllText(tmp, JsonSerializer.Serialize(this, Opt));
        File.Move(tmp, PathOf, true);
    }

    public static Journal? Load()
    {
        try { return File.Exists(PathOf) ? JsonSerializer.Deserialize<Journal>(File.ReadAllText(PathOf)) : null; }
        catch (Exception e) { Log.Error("state.json", e); return null; }
    }

    public static void Archive()
    {
        if (File.Exists(PathOf)) File.Move(PathOf, System.IO.Path.Combine(Log.Dir, $"state-{DateTime.Now:yyyyMMdd-HHmmss}.json"), true);
    }
}
