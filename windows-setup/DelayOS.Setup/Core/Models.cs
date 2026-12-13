// Plain data the planner works on. Filled from the real system (Platform/Probe.cs) or from mock
// data (Platform/MockSystem.cs, tests). No Windows API in here: the planner is unit tested.
using System;
using System.Collections.Generic;
using System.Linq;

namespace DelayOS.Setup.Core;

public static class Units
{
    public const long MiB = 1024L * 1024;
    public const long GiB = 1024L * MiB;

    public static long AlignDown(long v, long a) => v / a * a;
    public static long AlignUp(long v, long a) => (v + a - 1) / a * a;

    /// <summary>Sizes the way Explorer shows them (binary units, "GB").</summary>
    public static string Gb(long bytes)
    {
        double g = bytes / (double)GiB;
        if (g >= 100) return $"{g:0} GB";
        if (g >= 1) return $"{g:0.#} GB";
        return $"{bytes / (double)MiB:0} MB";
    }
}

public static class GptTypes
{
    public const string Esp = "{c12a7328-f81f-11d2-ba4b-00a0c93ec93b}";
    public const string Msr = "{e3c9e316-0b5c-4db8-817d-f92df00215ae}";
    public const string BasicData = "{ebd0a0a2-b9e5-4433-87c0-68b6b72699c7}";
    public const string WinRecovery = "{de94bba4-06d1-4d40-a16a-bfd50179d6ac}";
    public const string LinuxData = "{0fc63daf-8483-4772-8e79-3d69d8477de4}";
    public const string LinuxRootX64 = "{4f68bce3-e8cd-4db1-96e7-fbcaf984b709}";

    public static bool Is(string? a, string b) => string.Equals(Norm(a), Norm(b), StringComparison.OrdinalIgnoreCase);
    public static string Norm(string? g) => (g ?? "").Trim().Trim('{', '}').ToLowerInvariant();
}

public enum InstallMode { Full, Minimal }
public enum TargetKind { BesideWindows, OtherDisk }
public enum StartChoice { Install, Usb, IsoOnly, Uninstall }

public sealed class PartInfo
{
    public int Number { get; set; }
    public long Offset { get; set; }
    public long Size { get; set; }
    public string GptType { get; set; } = "";
    public string Guid { get; set; } = "";
    public string DriveLetter { get; set; } = "";
    public bool IsSystem { get; set; }     // the EFI system partition Windows booted from
    public bool IsBoot { get; set; }       // the partition Windows runs from (C:)
    public string Type { get; set; } = ""; // "Basic", "System", "Reserved", "Recovery", "Unknown"
    public long End => Offset + Size;
}

public sealed class DiskInfo
{
    public int Number { get; set; }
    public string FriendlyName { get; set; } = "";
    public long Size { get; set; }
    public string PartitionStyle { get; set; } = "";   // GPT, MBR, RAW
    public string BusType { get; set; } = "";          // NVMe, SATA, USB, SD, ...
    public bool IsSystem { get; set; }
    public bool IsBoot { get; set; }
    public bool IsReadOnly { get; set; }
    public bool IsOffline { get; set; }
    public bool IsRemovable { get; set; }
    public string Guid { get; set; } = "";
    public string UniqueId { get; set; } = "";
    public string SerialNumber { get; set; } = "";
    public int LogicalSectorSize { get; set; } = 512;
    public List<PartInfo> Partitions { get; set; } = new();

    public bool IsGpt => string.Equals(PartitionStyle, "GPT", StringComparison.OrdinalIgnoreCase);
    public bool IsRaw => string.Equals(PartitionStyle, "RAW", StringComparison.OrdinalIgnoreCase);
    public bool HoldsWindows => IsSystem || IsBoot || Partitions.Any(p => p.IsBoot || p.IsSystem);
    public bool IsUsbLike => BusType.Equals("USB", StringComparison.OrdinalIgnoreCase)
                             || BusType.Equals("SD", StringComparison.OrdinalIgnoreCase)
                             || BusType.Equals("MMC", StringComparison.OrdinalIgnoreCase);
    public string Title => $"디스크 {Number}: {(string.IsNullOrWhiteSpace(FriendlyName) ? "이름 없음" : FriendlyName.Trim())} ({Units.Gb(Size)})";
}

/// <summary>C: (the partition Windows runs from) and what Windows says about shrinking it.</summary>
public sealed class WindowsVolume
{
    public int DiskNumber { get; set; }
    public int PartitionNumber { get; set; }
    public long Offset { get; set; }
    public long PartSize { get; set; }
    public long SupportedMin { get; set; }   // Get-PartitionSupportedSize SizeMin
    public long SupportedMax { get; set; }
    public long FsFree { get; set; }         // Get-Volume SizeRemaining
    public long IsoReserve { get; set; }     // planning only: part of the free space the ISO download will take (already taken out of FsFree)
    public string FileSystem { get; set; } = "NTFS";
    public long Used => PartSize - FsFree;
}

public sealed class SystemFacts
{
    public bool IsAdmin { get; set; }
    public bool IsUefi { get; set; }
    public bool Is64Bit { get; set; } = true;
    public bool SecureBoot { get; set; }
    public bool BitLockerOn { get; set; }
    public string BitLockerText { get; set; } = "";
    public bool FastStartup { get; set; }
    public long RamBytes { get; set; }
    public long EspFree { get; set; } = -1;   // -1: unknown
    public long EspSize { get; set; } = -1;
    public string WindowsVersion { get; set; } = "";
    public WindowsVolume? C { get; set; }
    public List<DiskInfo> Disks { get; set; } = new();

    public DiskInfo? SystemDisk => C == null ? Disks.FirstOrDefault(d => d.HoldsWindows) : Disks.FirstOrDefault(d => d.Number == C.DiskNumber);
}

public readonly record struct Region(long Start, long End)
{
    public long Size => End - Start;
    public override string ToString() => $"[{Start}..{End}) {Units.Gb(Size)}";
}
