// Where DelayOS goes and how big: every number the wizard shows and every offset the preparation
// uses comes from here. Pure functions over SystemFacts, unit tested with mock disks
// (DelayOS.Setup.Tests). The Linux side (delay-autoinstall) checks the same layout again before it
// writes anything: the free region that ends exactly where the staging partition starts.
//
// Layout made for "Windows 옆에" (C: is shrunk by DelayOS + staging; nothing else moves):
//   ... | C: (smaller) | free space for DelayOS | DELAYSETUP (FAT32 staging) | (what followed C: before)
// Layout made for "다른 드라이브" (largest free region of a disk without Windows):
//   ... | free space for DelayOS (+ its own EFI partition if the disk has none) | DELAYSETUP |
// After the installation the staging partition is deleted and DelayOS grows into it.
using System;
using System.Collections.Generic;
using System.Linq;

namespace DelayOS.Setup.Core;

public sealed class SizeLimits
{
    public bool Possible { get; init; }
    public string Reason { get; init; } = "";
    public long Min { get; init; }
    public long Max { get; init; }
    public long Default { get; init; }
    public long Staging { get; init; }
    public long WinReserve { get; init; }
}

public sealed class DiskChoice
{
    public DiskInfo Disk { get; init; } = new();
    public bool Eligible { get; init; }
    public string Reason { get; init; } = "";
    public Region Free { get; init; }
    public long DelayBytes { get; init; }
}

public sealed class InstallPlan
{
    public TargetKind Target { get; set; }
    public InstallMode Mode { get; set; }
    public int DiskNumber { get; set; }
    public string DiskUniqueId { get; set; } = "";
    public long DiskSize { get; set; }
    public bool InitializeDisk { get; set; }        // other disk, still RAW: Initialize-Disk -PartitionStyle GPT
    public int CPartitionNumber { get; set; }
    public long COffset { get; set; }
    public long COldSize { get; set; }
    public long CNewSize { get; set; }
    public long StagingOffset { get; set; }
    public long StagingSize { get; set; }
    public long RootStart { get; set; }
    public long RootEnd { get; set; }
    public long RootBytes => RootEnd - RootStart;
    public long ShrinkBytes => COldSize - CNewSize;
    public long FinalDelayBytes => RootBytes + StagingSize; // after the staging partition is merged
}

public static class Planner
{
    public static readonly long MinFull = 20 * Units.GiB;        // measured: Full 8.5 GiB, Minimal 6.5 GiB right after installation (docs/install-edition.md)
    public static readonly long MinMinimal = 15 * Units.GiB;     // Calamares requiredStorage is 20 for both
    public static readonly long DefaultFull = 80 * Units.GiB;
    public static readonly long DefaultMinimal = 40 * Units.GiB;
    public static readonly long ShrinkSafety = 1 * Units.GiB;    // never down to SizeMin itself
    public static readonly long EspNeed = 32 * Units.MiB;        // shim, MokManager, GRUB, fallback copy, recovery loader
    public static readonly long EstimatedIso = 5632 * Units.MiB; // before the ISO size is known (2026.11: 5.0 GiB)
    public const long MinFreeRegion = 16 * Units.MiB;

    public static long MinFor(InstallMode m) => m == InstallMode.Minimal ? MinMinimal : MinFull;
    public static long DefaultFor(InstallMode m) => m == InstallMode.Minimal ? DefaultMinimal : DefaultFull;

    /// <summary>Free space Windows keeps on C: after the shrink: 20 GB or 10 % of C:, whichever is more.</summary>
    public static long WinReserve(WindowsVolume c) => Math.Max(20 * Units.GiB, Units.AlignUp(c.PartSize / 10, Units.GiB));

    /// <summary>Size of the FAT32 staging partition for an ISO of this size (all files + 2 % + 128 MiB).</summary>
    public static long StagingFor(long isoBytes)
    {
        if (isoBytes <= 0) isoBytes = EstimatedIso;
        long s = Units.AlignUp(isoBytes + isoBytes / 50 + 128 * Units.MiB, 64 * Units.MiB);
        return Math.Clamp(s, 1 * Units.GiB, 30 * Units.GiB); // Format-Volume makes FAT32 up to 32 GB
    }

    /// <summary>Unallocated regions of a GPT disk, 1 MiB aligned (first MiB and last MiB are GPT's).</summary>
    public static List<Region> FreeRegions(DiskInfo d)
    {
        var res = new List<Region>();
        long first = Units.MiB, last = Units.AlignDown(d.Size - Units.MiB, Units.MiB);
        long cur = first;
        foreach (var p in d.Partitions.OrderBy(p => p.Offset))
        {
            if (p.Offset > cur) Add(cur, p.Offset);
            cur = Math.Max(cur, p.End);
        }
        if (last > cur) Add(cur, last);
        return res;

        void Add(long s, long e)
        {
            s = Units.AlignUp(s, Units.MiB); e = Units.AlignDown(Math.Min(e, last), Units.MiB);
            if (e - s >= MinFreeRegion) res.Add(new Region(s, e));
        }
    }

    public static Region? LargestFree(DiskInfo d)
    {
        var r = FreeRegions(d);
        return r.Count == 0 ? null : r.OrderByDescending(x => x.Size).First();
    }

    /// <summary>Basic requirements for installing DelayOS on this PC at all (both targets).</summary>
    public static string? PcProblem(SystemFacts f)
    {
        if (!f.Is64Bit) return "64비트 Windows에서만 설치할 수 있습니다.";
        if (!f.IsUefi) return "이 PC는 BIOS(레거시) 방식으로 부팅합니다. 설치 도우미는 UEFI PC만 지원합니다. 'USB 만들기'로 설치하세요.";
        if (f.RamBytes > 0 && f.RamBytes < 2 * Units.GiB) return "메모리가 2 GB보다 적어 설치할 수 없습니다.";
        return null;
    }

    public static SizeLimits BesideWindows(SystemFacts f, InstallMode mode, long isoBytes)
    {
        long staging = StagingFor(isoBytes);
        string? pc = PcProblem(f);
        if (pc != null) return No(pc);
        var c = f.C;
        var disk = f.SystemDisk;
        if (c == null || disk == null) return No("Windows가 설치된 파티션(C:)을 찾지 못했습니다.");
        if (!disk.IsGpt) return No("Windows 디스크가 GPT 방식이 아닙니다(MBR). 'USB 만들기'로 설치하세요.");
        if (!string.Equals(c.FileSystem, "NTFS", StringComparison.OrdinalIgnoreCase)) return No($"C: 드라이브가 NTFS가 아닙니다({c.FileSystem}).");
        if (f.EspFree >= 0 && f.EspFree < EspNeed)
            return No($"EFI 시스템 파티션에 빈 공간이 {Units.Gb(f.EspFree)}뿐입니다(최소 {Units.Gb(EspNeed)}). '다른 드라이브'나 'USB 만들기'를 쓰세요.");
        long reserve = WinReserve(c);
        long shrinkable = c.PartSize - c.SupportedMin - ShrinkSafety;
        long byFree = c.FsFree - reserve;
        long maxTotal = Math.Min(shrinkable, byFree);
        long max = Units.AlignDown(maxTotal - staging, Units.GiB);
        long min = MinFor(mode);
        if (max < min)
        {
            string why = shrinkable < byFree
                ? $"Windows가 C: 드라이브를 {Units.Gb(Math.Max(0, c.PartSize - c.SupportedMin))}까지만 줄일 수 있다고 알려 왔습니다(움직일 수 없는 파일이 끝 쪽에 있음)."
                // the number Explorer shows; the ISO that will be downloaded to C: is named separately
                // (the page said "9.1 GB free" on a drive with 14.6 GB free)
                : $"C: 드라이브의 빈 공간이 {Units.Gb(c.FsFree + c.IsoReserve)}입니다"
                  + (c.IsoReserve > 0 ? $"(내려받을 ISO가 그중 {Units.Gb(c.IsoReserve)}를 씁니다. 다른 드라이브에 받아 둔 ISO 파일을 쓰면 그만큼 남습니다)" : "")
                  + $". Windows용으로 {Units.Gb(reserve)}를 남겨야 합니다.";
            return No($"공간이 부족합니다. DelayOS에 최소 {Units.Gb(min)}와 설치 파일용 {Units.Gb(staging)}가 필요합니다. {why}", staging, reserve);
        }
        long def = Math.Clamp(DefaultFor(mode), min, max);
        return new SizeLimits { Possible = true, Min = min, Max = max, Default = def, Staging = staging, WinReserve = reserve };

        SizeLimits No(string r, long s = 0, long w = 0) => new() { Possible = false, Reason = r, Staging = s, WinReserve = w };
    }

    public static InstallPlan PlanBesideWindows(SystemFacts f, InstallMode mode, long delayBytes, long isoBytes)
    {
        var lim = BesideWindows(f, mode, isoBytes);
        if (!lim.Possible) throw new PlanException(lim.Reason);
        if (delayBytes < lim.Min || delayBytes > lim.Max)
            throw new PlanException($"DelayOS 크기는 {Units.Gb(lim.Min)}에서 {Units.Gb(lim.Max)} 사이여야 합니다.");
        var c = f.C!;
        var disk = f.SystemDisk!;
        long oldEnd = c.Offset + c.PartSize;
        long newSize = Units.AlignDown(c.PartSize - delayBytes - lim.Staging, Units.MiB);
        var p = new InstallPlan
        {
            Target = TargetKind.BesideWindows, Mode = mode, DiskNumber = disk.Number, DiskUniqueId = disk.UniqueId, DiskSize = disk.Size,
            CPartitionNumber = c.PartitionNumber, COffset = c.Offset, COldSize = c.PartSize, CNewSize = newSize,
            StagingSize = lim.Staging, StagingOffset = Units.AlignDown(oldEnd - lim.Staging, Units.MiB),
        };
        p.RootStart = Units.AlignUp(c.Offset + newSize, Units.MiB);
        p.RootEnd = p.StagingOffset;
        Validate(p, f);
        return p;
    }

    public static List<DiskChoice> OtherDisks(SystemFacts f, InstallMode mode, long isoBytes)
    {
        long staging = StagingFor(isoBytes);
        long need = MinFor(mode) + staging + 512 * Units.MiB; // + an EFI partition if the disk has none
        var list = new List<DiskChoice>();
        foreach (var d in f.Disks.OrderBy(d => d.Number))
        {
            string? why = null;
            Region free = default;
            if (d.HoldsWindows || (f.C != null && d.Number == f.C.DiskNumber)) why = "Windows가 설치된 디스크입니다('Windows 옆에'를 고르세요).";
            else if (d.IsUsbLike) why = "USB 저장 장치에는 설치하지 않습니다('USB 만들기'를 쓰세요).";
            else if (d.IsReadOnly) why = "읽기 전용 디스크입니다.";
            else if (d.IsOffline) why = "오프라인 디스크입니다. 디스크 관리에서 온라인으로 바꾸세요.";
            else if (d.Partitions.Any(p => p.IsBoot || p.IsSystem || GptTypes.Is(p.GptType, GptTypes.WinRecovery)))
                why = "Windows 파티션이 있는 디스크입니다.";
            else if (d.IsRaw) free = new Region(Units.MiB + 128 * Units.MiB, Units.AlignDown(d.Size - Units.MiB, Units.MiB));
            else if (!d.IsGpt) why = "MBR 방식 디스크입니다. 설치 도우미는 GPT 디스크만 씁니다(기존 파티션은 바꾸지 않습니다).";
            else
            {
                var r = LargestFree(d);
                if (r == null) why = "빈(할당되지 않은) 공간이 없습니다. 기존 파티션은 지우지 않습니다.";
                else free = r.Value;
            }
            if (why == null && free.Size < need)
                why = $"빈 공간이 {Units.Gb(free.Size)}입니다(최소 {Units.Gb(need)} 필요). 기존 파티션은 지우지 않습니다.";
            list.Add(new DiskChoice
            {
                Disk = d, Eligible = why == null, Reason = why ?? (d.IsRaw ? "초기화되지 않은 빈 디스크" : $"빈 공간 {Units.Gb(free.Size)}"),
                Free = free, DelayBytes = why == null ? free.Size - staging : 0,
            });
        }
        return list;
    }

    public static InstallPlan PlanOtherDisk(SystemFacts f, InstallMode mode, int diskNumber, long isoBytes)
    {
        string? pc = PcProblem(f);
        if (pc != null) throw new PlanException(pc);
        var ch = OtherDisks(f, mode, isoBytes).FirstOrDefault(c => c.Disk.Number == diskNumber)
                 ?? throw new PlanException("고른 디스크를 찾지 못했습니다.");
        if (!ch.Eligible) throw new PlanException(ch.Reason);
        long staging = StagingFor(isoBytes);
        var p = new InstallPlan
        {
            Target = TargetKind.OtherDisk, Mode = mode, DiskNumber = ch.Disk.Number, DiskUniqueId = ch.Disk.UniqueId, DiskSize = ch.Disk.Size,
            InitializeDisk = ch.Disk.IsRaw, StagingSize = staging,
            StagingOffset = Units.AlignDown(ch.Free.End - staging, Units.MiB),
            RootStart = ch.Free.Start,
        };
        p.RootEnd = p.StagingOffset;
        Validate(p, f);
        return p;
    }

    /// <summary>Invariants checked again right before anything is written (and by the tests).</summary>
    public static void Validate(InstallPlan p, SystemFacts f)
    {
        var disk = f.Disks.FirstOrDefault(d => d.Number == p.DiskNumber) ?? throw new PlanException("디스크가 사라졌습니다.");
        if (p.StagingSize < Units.GiB || p.StagingOffset % Units.MiB != 0) throw new PlanException("설치 파일 파티션 계산이 잘못되었습니다.");
        if (p.RootStart % Units.MiB != 0 || p.RootEnd % Units.MiB != 0) throw new PlanException("정렬되지 않은 위치입니다.");
        if (p.RootEnd != p.StagingOffset) throw new PlanException("DelayOS 공간과 설치 파일 파티션이 붙어 있지 않습니다.");
        if (p.RootBytes < MinFor(p.Mode) - 2 * Units.MiB) throw new PlanException("DelayOS 공간이 최소 크기보다 작습니다.");
        if (p.StagingOffset + p.StagingSize > disk.Size - Units.MiB) throw new PlanException("설치 파일 파티션이 디스크 밖으로 나갑니다.");
        long lo = p.RootStart, hi = p.StagingOffset + p.StagingSize;
        if (p.Target == TargetKind.BesideWindows)
        {
            var c = f.C ?? throw new PlanException("C: 정보가 없습니다.");
            if (c.DiskNumber != p.DiskNumber || c.PartitionNumber != p.CPartitionNumber || c.Offset != p.COffset || c.PartSize != p.COldSize)
                throw new PlanException("C: 드라이브가 계획을 세운 뒤에 바뀌었습니다. 처음부터 다시 하세요.");
            if (p.CNewSize < c.SupportedMin + ShrinkSafety) throw new PlanException("Windows가 허용하는 것보다 C:를 더 줄이려 합니다.");
            if (c.FsFree - p.ShrinkBytes < WinReserve(c) - Units.MiB) throw new PlanException("Windows에 남는 빈 공간이 너무 적습니다.");
            if (lo < c.Offset + p.CNewSize || hi > c.Offset + c.PartSize) throw new PlanException("새 공간이 C: 드라이브가 비운 자리 밖으로 나갑니다.");
            foreach (var q in disk.Partitions.Where(q => q.Number != c.PartitionNumber))
                if (q.Offset < hi && q.End > lo) throw new PlanException($"파티션 {q.Number}과(와) 겹칩니다.");
        }
        else
        {
            if (disk.HoldsWindows) throw new PlanException("Windows가 있는 디스크는 '다른 드라이브'로 고를 수 없습니다.");
            if (disk.IsUsbLike) throw new PlanException("USB 디스크에는 설치하지 않습니다.");
            if (!p.InitializeDisk)
            {
                foreach (var q in disk.Partitions)
                    if (q.Offset < hi && q.End > lo) throw new PlanException($"파티션 {q.Number}과(와) 겹칩니다.");
            }
            else if (disk.Partitions.Count > 0 || !disk.IsRaw) throw new PlanException("초기화할 디스크에 파티션이 있습니다.");
        }
    }
}

public sealed class PlanException : Exception
{
    public PlanException(string m) : base(m) { }
}
