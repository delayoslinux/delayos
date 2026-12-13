// Reads the PC: disks and partitions (Get-Disk / Get-Partition), C: and how far Windows can shrink
// it (Get-PartitionSupportedSize), the EFI system partition, BitLocker (WMI + manage-bde), Fast
// Startup, firmware type and Secure Boot. Read-only.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json;
using DelayOS.Setup.Core;

namespace DelayOS.Setup.Platform;

public static class Probe
{
    const string Script = @"
$r = [ordered]@{}
$r.disks = @(Get-Disk | ForEach-Object {
  $d = $_
  [pscustomobject]@{
    Number = [int]$d.Number; FriendlyName = [string]$d.FriendlyName; Size = [int64]$d.Size
    PartitionStyle = [string]$d.PartitionStyle; BusType = [string]$d.BusType
    IsSystem = [bool]$d.IsSystem; IsBoot = [bool]$d.IsBoot; IsReadOnly = [bool]$d.IsReadOnly; IsOffline = [bool]$d.IsOffline
    Guid = [string]$d.Guid; UniqueId = [string]$d.UniqueId; SerialNumber = [string]$d.SerialNumber
    LogicalSectorSize = [int]$d.LogicalSectorSize
    Partitions = @(Get-Partition -DiskNumber $d.Number -ErrorAction SilentlyContinue | ForEach-Object {
      $dl = ''; if ($_.DriveLetter -and [int][char]$_.DriveLetter -ne 0) { $dl = [string]$_.DriveLetter }
      [pscustomobject]@{ Number = [int]$_.PartitionNumber; Offset = [int64]$_.Offset; Size = [int64]$_.Size
        GptType = [string]$_.GptType; Guid = [string]$_.Guid; DriveLetter = $dl
        IsSystem = [bool]$_.IsSystem; IsBoot = [bool]$_.IsBoot; Type = [string]$_.Type }
    })
  }
})
$sd = $env:SystemDrive.Substring(0, 1)
$c = Get-Partition -DriveLetter $sd
$s = Get-PartitionSupportedSize -DiskNumber $c.DiskNumber -PartitionNumber $c.PartitionNumber
$v = Get-Volume -DriveLetter $sd
$r.c = [pscustomobject]@{ DiskNumber = [int]$c.DiskNumber; PartitionNumber = [int]$c.PartitionNumber; Offset = [int64]$c.Offset
  PartSize = [int64]$c.Size; SupportedMin = [int64]$s.SizeMin; SupportedMax = [int64]$s.SizeMax
  FsFree = [int64]$v.SizeRemaining; FileSystem = [string]$v.FileSystem }
$r.espFree = -1; $r.espSize = -1
$esp = Get-Partition -DiskNumber $c.DiskNumber | Where-Object { $_.GptType -eq '{c12a7328-f81f-11d2-ba4b-00a0c93ec93b}' } | Select-Object -First 1
if ($esp) { try { $ev = Get-Volume -Partition $esp -ErrorAction Stop; $r.espFree = [int64]$ev.SizeRemaining; $r.espSize = [int64]$ev.Size } catch { } }
$r.bitlocker = -1
try {
  $bl = Get-CimInstance -Namespace 'root/CIMV2/Security/MicrosoftVolumeEncryption' -ClassName Win32_EncryptableVolume -Filter ""DriveLetter='$($sd):'"" -ErrorAction Stop
  if ($bl) { $r.bitlocker = [int]$bl.ProtectionStatus }
} catch { }
$r | ConvertTo-Json -Depth 6 -Compress
";

    public static SystemFacts Read()
    {
        Log.Write("PC 정보를 읽습니다");
        var f = new SystemFacts
        {
            IsAdmin = Native.IsAdmin(), IsUefi = Native.IsUefi(), Is64Bit = Environment.Is64BitOperatingSystem,
            SecureBoot = Native.SecureBootOn(), FastStartup = Native.FastStartupOn(), RamBytes = Native.RamBytes(),
            WindowsVersion = Native.WindowsVersion(),
        };
        string json = Proc.Ps(Script, 180_000);
        using var doc = JsonDocument.Parse(json);
        var root = doc.RootElement;
        foreach (var d in Arr(root, "disks"))
        {
            var di = new DiskInfo
            {
                Number = I(d, "Number"), FriendlyName = S(d, "FriendlyName"), Size = L(d, "Size"), PartitionStyle = S(d, "PartitionStyle"),
                BusType = S(d, "BusType"), IsSystem = B(d, "IsSystem"), IsBoot = B(d, "IsBoot"), IsReadOnly = B(d, "IsReadOnly"),
                IsOffline = B(d, "IsOffline"), Guid = S(d, "Guid"), UniqueId = S(d, "UniqueId"), SerialNumber = S(d, "SerialNumber").Trim(),
                LogicalSectorSize = Math.Max(512, I(d, "LogicalSectorSize")),
            };
            foreach (var p in Arr(d, "Partitions"))
                di.Partitions.Add(new PartInfo
                {
                    Number = I(p, "Number"), Offset = L(p, "Offset"), Size = L(p, "Size"), GptType = S(p, "GptType"), Guid = S(p, "Guid"),
                    DriveLetter = S(p, "DriveLetter"), IsSystem = B(p, "IsSystem"), IsBoot = B(p, "IsBoot"), Type = S(p, "Type"),
                });
            f.Disks.Add(di);
        }
        if (root.TryGetProperty("c", out var c) && c.ValueKind == JsonValueKind.Object)
            f.C = new WindowsVolume
            {
                DiskNumber = I(c, "DiskNumber"), PartitionNumber = I(c, "PartitionNumber"), Offset = L(c, "Offset"), PartSize = L(c, "PartSize"),
                SupportedMin = L(c, "SupportedMin"), SupportedMax = L(c, "SupportedMax"), FsFree = L(c, "FsFree"), FileSystem = S(c, "FileSystem"),
            };
        f.EspFree = L(root, "espFree"); f.EspSize = L(root, "espSize");
        int bl = I(root, "bitlocker");
        f.BitLockerText = ManageBdeStatus();
        // WMI ProtectionStatus: 0 off, 1 on, 2 unknown (locked). manage-bde is the fallback when WMI is unavailable.
        f.BitLockerOn = bl == 1 || bl == 2 || (bl < 0 && LooksProtected(f.BitLockerText));
        Log.Write($"UEFI={f.IsUefi} SecureBoot={f.SecureBoot} BitLocker={bl}/{f.BitLockerOn} FastStartup={f.FastStartup} RAM={Units.Gb(f.RamBytes)} " +
                  $"C: {(f.C == null ? "?" : $"{Units.Gb(f.C.PartSize)}, 빈 공간 {Units.Gb(f.C.FsFree)}, 최소 {Units.Gb(f.C.SupportedMin)}")} ESP 빈 공간 {(f.EspFree < 0 ? "?" : Units.Gb(f.EspFree))}");
        return f;
    }

    public static string ManageBdeStatus()
    {
        try
        {
            var r = Proc.Run(Proc.Tool("manage-bde.exe"), new[] { "-status", Environment.GetEnvironmentVariable("SystemDrive") ?? "C:" }, 60_000);
            return r.All;
        }
        catch (Exception e) { return "manage-bde: " + e.Message; }
    }

    /// <summary>"Protection On" / "보호 켜짐" in manage-bde's output (localised text, fallback only).</summary>
    public static bool LooksProtected(string manageBde) =>
        manageBde.Contains("Protection On", StringComparison.OrdinalIgnoreCase) || manageBde.Contains("보호 켜짐");

    static IEnumerable<JsonElement> Arr(JsonElement e, string n)
    {
        if (!e.TryGetProperty(n, out var a)) yield break;
        if (a.ValueKind == JsonValueKind.Array) { foreach (var x in a.EnumerateArray()) yield return x; }
        else if (a.ValueKind == JsonValueKind.Object) yield return a; // PowerShell 5 collapses one-element arrays
    }
    static string S(JsonElement e, string n) => e.TryGetProperty(n, out var v) && v.ValueKind == JsonValueKind.String ? v.GetString() ?? "" : "";
    static long L(JsonElement e, string n) => e.TryGetProperty(n, out var v) && v.ValueKind == JsonValueKind.Number ? v.GetInt64() : 0;
    static int I(JsonElement e, string n) => e.TryGetProperty(n, out var v) && v.ValueKind == JsonValueKind.Number ? v.GetInt32() : 0;
    static bool B(JsonElement e, string n) => e.TryGetProperty(n, out var v) && v.ValueKind == JsonValueKind.True;
}
