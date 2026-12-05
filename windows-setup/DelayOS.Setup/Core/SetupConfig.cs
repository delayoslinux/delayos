// Where the ISO comes from. There is no fixed public ISO download yet (docs/windows-setup.md), so
// the URL is configuration: built-in default below, overridden by DelayOS-Setup.json next to the exe
// or in %ProgramData%\DelayOS-Setup\, or by --iso-url / --sha256-url on the command line.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;

namespace DelayOS.Setup.Core;

public sealed class SetupConfig
{
    // GitHub "latest release" asset links of the DelayOS repository (the same place the [delayos]
    // package repository is published, docs/packaging.md). The release must carry these two files.
    public string IsoUrl { get; set; } = "https://github.com/delayoslinux/delayos/releases/latest/download/delayos-x86_64.iso";
    public string Sha256Url { get; set; } = "https://github.com/delayoslinux/delayos/releases/latest/download/delayos-x86_64.iso.sha256";
    public string ReleasePage { get; set; } = "https://github.com/delayoslinux/delayos/releases";
    /// <summary>Allow an ISO without a published checksum (local file only, after an explicit confirmation).</summary>
    public bool AllowUnverifiedLocalIso { get; set; } = true;

    public static SetupConfig Load(string exeDir, string dataDir, IReadOnlyList<string> args, Action<string>? log = null)
    {
        var cfg = new SetupConfig();
        foreach (var p in new[] { Path.Combine(dataDir, "DelayOS-Setup.json"), Path.Combine(exeDir, "DelayOS-Setup.json") })
        {
            try
            {
                if (!File.Exists(p)) continue;
                var o = JsonSerializer.Deserialize<SetupConfig>(File.ReadAllText(p), new JsonSerializerOptions { PropertyNameCaseInsensitive = true });
                if (o != null) { cfg = o; log?.Invoke("설정 파일: " + p); }
            }
            catch (Exception e) { log?.Invoke($"설정 파일을 읽지 못했습니다 ({p}): {e.Message}"); }
        }
        string? Arg(string name)
        {
            for (int i = 0; i < args.Count - 1; i++) if (args[i] == name) return args[i + 1];
            return null;
        }
        if (Arg("--iso-url") is { } u) cfg.IsoUrl = u;
        if (Arg("--sha256-url") is { } s) cfg.Sha256Url = s;
        foreach (var url in new[] { cfg.IsoUrl, cfg.Sha256Url })
            if (!Uri.TryCreate(url, UriKind.Absolute, out var uri) || uri.Scheme != Uri.UriSchemeHttps)
                throw new InvalidDataException("내려받기 주소는 https:// 이어야 합니다: " + url);
        return cfg;
    }

    public string IsoFileName => Path.GetFileName(new Uri(IsoUrl).AbsolutePath) is { Length: > 0 } n ? n : "delayos-x86_64.iso";
}

public static class UsbRules
{
    /// <summary>Disks offered for "USB 만들기": USB/SD only, never a disk Windows runs from.</summary>
    public static (bool Ok, string Reason) Check(DiskInfo d, long isoBytes)
    {
        if (!d.IsUsbLike) return (false, "USB 장치가 아닙니다.");
        if (d.HoldsWindows) return (false, "Windows가 있는 디스크입니다.");
        if (d.IsReadOnly) return (false, "쓰기 금지된 장치입니다.");
        if (d.Size < Math.Max(isoBytes, 1) + 64 * Units.MiB) return (false, $"용량이 부족합니다({Units.Gb(d.Size)}).");
        if (d.Size > 2048L * Units.GiB) return (false, "2 TB보다 큰 장치는 USB 메모리로 보지 않습니다.");
        return (true, "");
    }

    public static List<DiskInfo> Candidates(IEnumerable<DiskInfo> disks, long isoBytes) =>
        disks.Where(d => Check(d, isoBytes).Ok).OrderBy(d => d.Number).ToList();
}
