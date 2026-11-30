// What goes onto the staging partition besides the ISO's files: the kernel arguments that start
// the unattended installation, the patched GRUB configuration and the plan file that
// delay-autoinstall (profile/airootfs/usr/local/bin/delay-autoinstall) reads and checks.
// The format of the plan file is shared with that script: KEY=VALUE, ASCII, one per line.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

namespace DelayOS.Setup.Core;

public static class BootFiles
{
    public const string StagingLabel = "DELAYSETUP";          // FAT32 volume label (11 characters max)
    public const string PlanFileName = "delayos-autoinstall.conf";
    public const string GrubCfgPath = @"EFI\DelayOS\grub.cfg"; // what the signed GRUB reads (docs/secure-boot.md)
    public const string ShimPath = @"\EFI\BOOT\BOOTX64.EFI";   // shim (Secure Boot) or GRUB (unsigned ISO)
    public const string FirmwareEntryName = "DelayOS 설치";
    public const string Lang = "ko_KR.UTF-8";

    public static string ModeWord(InstallMode m) => m == InstallMode.Minimal ? "minimal" : "full";
    public static string TargetWord(TargetKind t) => t == TargetKind.OtherDisk ? "other-disk" : "beside-windows";

    /// <summary>Kernel arguments of the unattended installation (read from /proc/cmdline on the Linux side).
    /// systemd.wants= starts delay-autoinstall.service on this boot only; the live image does not enable it.</summary>
    public static string KernelArgs(InstallMode m, TargetKind t) =>
        $"delay.autoinstall=1 delay.autoinstall.mode={ModeWord(m)} delay.autoinstall.target={TargetWord(t)} delay.autoinstall.lang={Lang} systemd.wants=delay-autoinstall.service";

    /// <summary>Appends the arguments to every "linux" line that starts the live system.
    /// Returns the new text and how many lines were changed (0 = this is not a DelayOS grub.cfg).</summary>
    public static (string Text, int Count) PatchGrubCfg(string cfg, string args)
    {
        int n = 0;
        var nl = cfg.Contains("\r\n") ? "\r\n" : "\n";
        var lines = cfg.Replace("\r\n", "\n").Split('\n');
        for (int i = 0; i < lines.Length; i++)
        {
            var t = lines[i].TrimStart();
            if ((t.StartsWith("linux ") || t.StartsWith("linux\t") || t.StartsWith("linuxefi ")) && t.Contains("archisobasedir="))
            {
                if (!lines[i].Contains("delay.autoinstall=")) lines[i] = lines[i].TrimEnd() + " " + args;
                n++;
            }
        }
        return (string.Join(nl, lines), n);
    }

    /// <summary>systemd-boot entries of an ISO without the signed GRUB (loader/entries/*.conf).</summary>
    public static (string Text, int Count) PatchLoaderEntry(string entry, string args)
    {
        int n = 0;
        var nl = entry.Contains("\r\n") ? "\r\n" : "\n";
        var lines = entry.Replace("\r\n", "\n").Split('\n');
        for (int i = 0; i < lines.Length; i++)
        {
            if (lines[i].TrimStart().StartsWith("options") && lines[i].Contains("archisobasedir="))
            {
                if (!lines[i].Contains("delay.autoinstall=")) lines[i] = lines[i].TrimEnd() + " " + args;
                n++;
            }
        }
        return (string.Join(nl, lines), n);
    }

    public static string PlanFile(InstallPlan p, string stagingPartGuid, string diskGptGuid, string setupVersion, DateTime nowUtc)
    {
        var sb = new StringBuilder();
        sb.Append("# DelayOS 설치 도우미 (Windows) -> delay-autoinstall. docs/windows-setup.md\n");
        sb.Append("# Written before the restart; delay-autoinstall refuses to run when anything here does not match the disk.\n");
        void Kv(string k, object v) => sb.Append(k).Append('=').Append(Convert.ToString(v, CultureInfo.InvariantCulture)).Append('\n');
        Kv("DELAYOS_AUTOINSTALL", 1);
        Kv("MODE", ModeWord(p.Mode));
        Kv("TARGET", TargetWord(p.Target));
        Kv("STAGING_PARTUUID", GptTypes.Norm(stagingPartGuid));
        Kv("DISK_GUID", GptTypes.Norm(diskGptGuid));
        Kv("DISK_SIZE", p.DiskSize);
        Kv("ROOT_START", p.RootStart);
        Kv("ROOT_END", p.RootEnd);
        Kv("ROOT_MIN_BYTES", p.RootBytes);
        Kv("STAGING_OFFSET", p.StagingOffset);
        Kv("STAGING_SIZE", p.StagingSize);
        Kv("LANG", Lang);
        Kv("TIMEZONE", "Asia/Seoul");
        Kv("HOSTNAME", "delayos-pc");
        Kv("SETUP_VERSION", setupVersion);
        Kv("CREATED", nowUtc.ToString("yyyy-MM-ddTHH:mm:ssZ", CultureInfo.InvariantCulture));
        return sb.ToString();
    }

    public static Dictionary<string, string> ParsePlan(string text)
    {
        var d = new Dictionary<string, string>(StringComparer.Ordinal);
        foreach (var raw in text.Replace("\r\n", "\n").Split('\n'))
        {
            var l = raw.Trim();
            if (l.Length == 0 || l.StartsWith('#')) continue;
            int i = l.IndexOf('=');
            if (i > 0) d[l[..i]] = l[(i + 1)..];
        }
        return d;
    }
}

public static class Checksums
{
    static readonly Regex Gnu = new(@"^([0-9a-fA-F]{64})\s+\*?(.+)$");
    static readonly Regex Bsd = new(@"^SHA256\s*\((.+)\)\s*=\s*([0-9a-fA-F]{64})$");

    /// <summary>sha256 for <paramref name="fileName"/> from a sha256sum / BSD style list, or a lone hash.</summary>
    public static string? Find(string text, string fileName)
    {
        var entries = new List<(string Name, string Hash)>();
        foreach (var raw in text.Replace("\r\n", "\n").Split('\n'))
        {
            var l = raw.Trim();
            if (l.Length == 0 || l.StartsWith('#')) continue;
            var m = Gnu.Match(l);
            if (m.Success) { entries.Add((m.Groups[2].Value.Trim(), m.Groups[1].Value.ToLowerInvariant())); continue; }
            m = Bsd.Match(l);
            if (m.Success) { entries.Add((m.Groups[1].Value.Trim(), m.Groups[2].Value.ToLowerInvariant())); continue; }
            if (Regex.IsMatch(l, "^[0-9a-fA-F]{64}$")) entries.Add(("", l.ToLowerInvariant()));
        }
        var hit = entries.FirstOrDefault(e => string.Equals(System.IO.Path.GetFileName(e.Name), fileName, StringComparison.OrdinalIgnoreCase));
        if (hit.Hash != null) return hit.Hash;
        return entries.Count == 1 ? entries[0].Hash : null;
    }
}
