// Step 6 of the wizard: make the PC start the DelayOS installer once, in automatic mode.
//
//   1. check the ISO (mounted read-only): DelayOS live files, signed boot chain when Secure Boot is on
//   2. "다른 드라이브" and the disk is RAW: Initialize-Disk GPT (nothing else is on it)
//   3. "Windows 옆에": Resize-Partition shrinks C: (after Get-PartitionSupportedSize says it may)
//   4. New-Partition DELAYSETUP (FAT32) at the end of the freed space
//   5. copy the ISO's files onto it, verify sizes and airootfs.sha512
//   6. patch EFI\DelayOS\grub.cfg with delay.autoinstall=1 ..., write delayos-autoinstall.conf
//   7. optional: suspend BitLocker for the next restarts, turn Fast Startup off
//   8. bcdedit: firmware entry "DelayOS 설치" -> \EFI\BOOT\BOOTX64.EFI on DELAYSETUP, one-time boot (bootsequence)
//   9. scheduled task: if Windows starts again before DelayOS is installed, the app opens and offers retry / undo
//
// Existing partitions: only C: is changed, and only by Windows' own Resize-Partition. Every step is
// recorded in the Journal first; any failure runs Rollback, which undoes the recorded steps in reverse.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using DelayOS.Setup.Core;

namespace DelayOS.Setup.Platform;

public sealed class PrepOptions
{
    public bool SuspendBitLocker { get; set; } = true;
    public bool DisableFastStartup { get; set; } = true;
}

public sealed class Preparer
{
    public const string TaskName = "DelayOS-Setup";
    readonly IProgress<Progress> _progress;
    readonly bool _demo;
    public Journal J { get; private set; }

    public Preparer(IProgress<Progress> progress, bool demo, Journal? resume = null)
    {
        _progress = progress; _demo = demo; J = resume ?? new Journal();
    }

    void Say(string text, double frac) => _progress.Report(new Progress((long)(frac * 1000), 1000, 0, text));

    // ------------------------------------------------------------------------------------ main
    public async Task RunAsync(InstallPlan plan, string iso, PrepOptions opt, CancellationToken ct)
    {
        if (_demo) { await DemoAsync(ct); return; }
        // A journal that still lists steps (an earlier attempt whose rollback did not finish) is the only
        // record of the old C: size and of the partition and boot entry to remove: never write over it.
        var earlier = Journal.Load();
        if (earlier is { Plan: not null } && earlier.Done.Count > 0)
            throw new PlanException("이전 준비에서 되돌리지 못한 것이 남아 있습니다. 먼저 '모두 되돌리기'를 하세요.");
        J = new Journal { Plan = plan, IsoPath = iso, Status = "preparing" };
        J.Save();
        Log.Write($"=== 준비 시작: {plan.Target}, {plan.Mode}, 디스크 {plan.DiskNumber}, DelayOS {Units.Gb(plan.RootBytes)}, 설치 파일 {Units.Gb(plan.StagingSize)}");
        try
        {
            // ---- 1. the ISO (read directly: Windows' CDFS would show the DelayOS ISO without its real names)
            Say("ISO 파일을 확인하는 중…", 0.01);
            List<IsoEntry> files;
            using (var img = IsoImage.Open(iso)) files = CheckIso(img, plan.StagingSize);
            ct.ThrowIfCancellationRequested();

            // ---- 2./3. disk space
            var facts = Probe.Read();
            if (plan.Target == TargetKind.OtherDisk && plan.InitializeDisk)
            {
                Say("빈 디스크를 GPT로 초기화하는 중…", 0.03);
                var d = facts.Disks.First(x => x.Number == plan.DiskNumber);
                if (!d.IsRaw || d.Partitions.Count > 0 || d.UniqueId != plan.DiskUniqueId || d.HoldsWindows)
                    throw new PlanException("고른 디스크가 더 이상 빈 디스크가 아닙니다. 처음부터 다시 하세요.");
                Proc.Ps($"Initialize-Disk -Number {d.Number} -PartitionStyle GPT", 120_000);
                J.Mark(Steps.DiskInitialized);
                facts = Probe.Read();
                // Windows may have put a reserved partition (MSR) at the start: plan again on the real table
                var again = Planner.PlanOtherDisk(facts, plan.Mode, plan.DiskNumber, IsoSize(iso));
                again.InitializeDisk = false;
                plan = again; J.Plan = plan; J.Save();
            }
            Planner.Validate(plan, facts);
            var disk = facts.Disks.First(x => x.Number == plan.DiskNumber);
            if (disk.UniqueId != plan.DiskUniqueId) throw new PlanException("디스크 번호가 바뀌었습니다. 처음부터 다시 하세요.");
            J.DiskGptGuid = GptTypes.Norm(disk.Guid);
            if (J.DiskGptGuid.Length != 36) throw new PlanException("디스크의 GPT 식별자를 읽지 못했습니다.");

            if (plan.Target == TargetKind.BesideWindows)
            {
                Say($"C: 드라이브를 {Units.Gb(plan.ShrinkBytes)} 줄이는 중… (몇 분 걸릴 수 있습니다)", 0.05);
                ShrinkC(plan);
            }
            ct.ThrowIfCancellationRequested();

            // ---- 4. staging partition
            Say("설치 파일용 파티션(DELAYSETUP)을 만드는 중…", 0.10);
            CreateStaging(plan);
            ct.ThrowIfCancellationRequested();

            // ---- 5. files
            string dst = J.StagingLetter + @":\";
            using (var img = IsoImage.Open(iso))
            {
                files = CheckIso(img, plan.StagingSize);
                await Task.Run(() => Copy(img, dst, files, 0.12, 0.80, ct), ct);
                J.Mark(Steps.FilesCopied);
                Say("복사한 파일을 확인하는 중…", 0.80);
                await VerifyAsync(img, dst, files, ct);
            }

            // ---- 6. automatic mode
            Say("자동 설치를 설정하는 중…", 0.93);
            WriteAutoinstall(dst, plan);

            // ---- 7. BitLocker / Fast Startup
            var now = Probe.Read();
            if (now.BitLockerOn && opt.SuspendBitLocker)
            {
                Say("BitLocker를 잠시 일시 중지하는 중…", 0.95);
                var sd = Environment.GetEnvironmentVariable("SystemDrive") ?? "C:";
                var r = Proc.Run(Proc.Tool("manage-bde.exe"), new[] { "-protectors", "-disable", sd, "-RebootCount", "3" }, 60_000);
                if (!r.Ok) throw new ToolException("BitLocker를 일시 중지하지 못했습니다: " + r.All);
                J.Mark(Steps.BitLockerSuspended);
            }
            if (opt.DisableFastStartup && Native.FastStartupOn())
            {
                J.HiberbootOld = Native.HiberbootValue();
                J.Mark(Steps.FastStartupChanged);
                Native.SetHiberboot(0);
            }

            // ---- 8. firmware boot entry
            Say("다음 시작 때 DelayOS 설치 프로그램이 열리도록 하는 중…", 0.97);
            J.BootFirst = now.SecureBoot; // the MokManager screen restarts the PC: the one-time entry must survive it
            AddBootEntry();
            HideStaging();

            // ---- 9. come back here if Windows starts again first
            CreateResumeTask();
            J.Status = "ready"; J.Save();
            Say("준비가 끝났습니다.", 1.0);
            Log.Write("=== 준비 완료: 다시 시작하면 DelayOS가 설치됩니다");
        }
        catch (Exception e)
        {
            Log.Error("준비", e);
            J.LastError = e is OperationCanceledException ? "취소함" : e.Message;
            J.Status = "failed"; J.Save();
            Say("되돌리는 중…", 1.0);
            var left = Rollback(J);
            if (left.Count > 0)
                throw new ToolException(J.LastError + "\n\n되돌리지 못한 것: " + string.Join(", ", left) + "\n기록: " + Log.FilePath);
            throw;
        }
    }

    // ------------------------------------------------------------------------------------ ISO
    public static long IsoSize(string iso) => File.Exists(iso) ? new FileInfo(iso).Length : 0;

    /// <summary>The ISO must be a DelayOS live medium; returns its files (real Rock Ridge names).</summary>
    public static List<IsoEntry> CheckIso(IsoImage img, long stagingSize)
    {
        Log.Write($"ISO 이름: {img.NameSource}, 파일 {img.Files.Count}개");
        bool Has(string p) => img.Files.Any(f => f.Path.Equals(p, StringComparison.OrdinalIgnoreCase));
        string[] must = { @"arch\x86_64\airootfs.sfs", @"arch\x86_64\airootfs.sha512", @"arch\boot\x86_64\vmlinuz-linux-delayos",
                          @"arch\boot\x86_64\initramfs-linux-delayos.img", @"EFI\BOOT\BOOTx64.EFI" };
        foreach (var m in must)
            if (!Has(m)) throw new InvalidDataException($"DelayOS ISO가 아닙니다({m} 없음).");
        if (!Has(BootFiles.GrubCfgPath) && !img.Files.Any(f => f.Path.StartsWith(@"loader\entries\", StringComparison.OrdinalIgnoreCase)))
            throw new InvalidDataException(@"ISO에 UEFI 부팅 설정(EFI\DelayOS\grub.cfg)이 없습니다.");
        if (Native.SecureBootOn() && (!Has("delayos-general-ca.cer") || !Has(@"EFI\BOOT\mmx64.efi")))
            throw new InvalidDataException("이 PC는 Secure Boot가 켜져 있는데, 이 ISO에는 서명된 부팅 파일이 없습니다. Secure Boot를 지원하는 DelayOS ISO를 쓰세요.");
        var big = img.Files.FirstOrDefault(f => f.Size >= 4L * Units.GiB);
        if (big != null) throw new InvalidDataException($"4 GB 이상인 파일이 있어 FAT32에 넣을 수 없습니다: {big.Path}");
        long total = img.Files.Sum(f => f.Size);
        Log.Write($"ISO: {total} 바이트");
        if (total + 64 * Units.MiB > stagingSize) throw new InvalidDataException("ISO가 계획한 설치 파일 파티션보다 큽니다. 처음부터 다시 하세요.");
        return img.Files.ToList();
    }

    // ------------------------------------------------------------------------------------ disk
    void ShrinkC(InstallPlan p)
    {
        // recorded BEFORE Resize-Partition runs (a timeout or a crash may still have shrunk C:):
        // Rollback grows C: back only when it is smaller than its old size, so this is safe either way
        J.Mark(Steps.CShrunk);
        // C: must still be exactly what the plan saw; SizeMin is asked again right before the shrink
        string outp = Proc.Ps(ResizeLock + $@"
$p = Get-Partition -DiskNumber {p.DiskNumber} -PartitionNumber {p.CPartitionNumber}
if (-not $p.IsBoot) {{ throw 'partition {p.CPartitionNumber} is not the Windows partition' }}
if ([int64]$p.Offset -ne {p.COffset} -or [int64]$p.Size -ne {p.COldSize}) {{ throw 'C: changed since the plan' }}
$s = Get-PartitionSupportedSize -DiskNumber {p.DiskNumber} -PartitionNumber {p.CPartitionNumber}
if ({p.CNewSize} -lt [int64]$s.SizeMin) {{ throw ('Windows allows shrinking only to ' + $s.SizeMin) }}
Resize-Partition -DiskNumber {p.DiskNumber} -PartitionNumber {p.CPartitionNumber} -Size {p.CNewSize}
[int64](Get-Partition -DiskNumber {p.DiskNumber} -PartitionNumber {p.CPartitionNumber}).Size", 3_600_000);
        if (!long.TryParse(outp.Split('\n').Last().Trim(), out long now) || now != p.CNewSize)
            throw new ToolException($"C: 드라이브 크기가 예상과 다릅니다({outp}).");
        Log.Write($"C: {p.COldSize} -> {p.CNewSize} 바이트");
    }

    // Held by the PowerShell that resizes C: until it ends. When the app is closed in Task Manager that
    // PowerShell lives on and finishes the shrink (minutes on a full disk). The undo of the next start
    // found C: still at its old size, did nothing and filed the journal away, and then the shrink
    // landed: C: smaller for good with no record. Rollback takes the same lock first, so it runs
    // after the resize has ended (an abandoned lock = that PowerShell is gone, which is fine too).
    const string ResizeLock = @"
try {
  $delayLock = New-Object System.Threading.Mutex($false, 'Global\DelayOS-Setup-Resize')
  [void]$delayLock.WaitOne([TimeSpan]::FromHours(2))
} catch { }
";

    /// <summary>PowerShell that sets $dn to the number of the journal's disk. Disk numbers change between
    /// starts (a USB stick plugged in, another controller order), the GPT disk GUID does not: with the
    /// stored number alone the staging partition was "not found" on the wrong disk, which read as
    /// "DelayOS is installed" (boot entry and journal removed) or as "everything undone".</summary>
    static string DiskRef(Journal j)
    {
        var p = j.Plan!;
        if (j.DiskGptGuid.Length != 36) return $"$dn = {p.DiskNumber}\n";
        return $@"
$delayDisk = @(Get-Disk | Where-Object {{ $_.Guid -eq '{{{j.DiskGptGuid}}}' }})
if ($delayDisk.Count -ne 1) {{ throw 'the disk of the DelayOS preparation was not found (is it connected?)' }}
$dn = [int]$delayDisk[0].Number
";
    }

    void CreateStaging(InstallPlan p)
    {
        // recorded before New-Partition: until the GUID is known, Rollback finds it by its exact place
        // (that place was unallocated when the plan was checked, so whatever sits exactly there is ours)
        J.Mark(Steps.StagingCreated);
        string json = Proc.Ps($@"
$n = New-Partition -DiskNumber {p.DiskNumber} -Offset {p.StagingOffset} -Size {p.StagingSize} -GptType '{GptTypes.BasicData}'
[pscustomobject]@{{ Number = [int]$n.PartitionNumber; Guid = [string]$n.Guid; Offset = [int64]$n.Offset; Size = [int64]$n.Size }} | ConvertTo-Json -Compress", 180_000);
        using (var doc = JsonDocument.Parse(json))
        {
            var r = doc.RootElement;
            J.StagingNumber = r.GetProperty("Number").GetInt32();
            J.StagingGuid = GptTypes.Norm(r.GetProperty("Guid").GetString());
            J.Save();
            if (r.GetProperty("Offset").GetInt64() != p.StagingOffset || r.GetProperty("Size").GetInt64() != p.StagingSize)
                throw new ToolException("설치 파일 파티션이 계획과 다른 위치에 만들어졌습니다.");
        }
        if (J.StagingGuid.Length != 36) throw new ToolException("새 파티션의 GUID를 읽지 못했습니다.");
        string letter = Proc.Ps($@"
$p = Get-Partition -DiskNumber {p.DiskNumber} | Where-Object {{ $_.Guid -eq '{{{J.StagingGuid}}}' }}
if (-not $p) {{ throw 'staging partition not found' }}
$p | Format-Volume -FileSystem FAT32 -NewFileSystemLabel '{BootFiles.StagingLabel}' -Force -Confirm:$false | Out-Null
$p | Add-PartitionAccessPath -AssignDriveLetter
[string](Get-Partition -DiskNumber {p.DiskNumber} -PartitionNumber $p.PartitionNumber).DriveLetter", 600_000);
        letter = letter.Split('\n').Last().Trim();
        if (!Regex.IsMatch(letter, "^[A-Z]$")) throw new ToolException("새 파티션에 드라이브 문자를 붙이지 못했습니다.");
        J.StagingLetter = letter; J.Save();
        Log.Write($"설치 파일 파티션: 번호 {J.StagingNumber}, {{{J.StagingGuid}}}, {letter}:");
    }

    void Copy(IsoImage img, string dst, List<IsoEntry> files, double from, double to, CancellationToken ct)
    {
        long total = files.Sum(f => f.Size), done = 0;
        var buf = new byte[4 << 20];
        var sw = System.Diagnostics.Stopwatch.StartNew();
        foreach (var f in files)
        {
            ct.ThrowIfCancellationRequested();
            string t = Path.Combine(dst, f.Path);
            Directory.CreateDirectory(Path.GetDirectoryName(t)!);
            using (var o = new FileStream(t, FileMode.Create, FileAccess.Write, FileShare.None, 1 << 20))
            {
                img.CopyTo(f, o, buf, n =>
                {
                    done += n;
                    if (sw.ElapsedMilliseconds > 300)
                    {
                        sw.Restart();
                        ct.ThrowIfCancellationRequested();
                        double x = from + (to - from) * done / Math.Max(1, total);
                        _progress.Report(new Progress((long)(x * 1000), 1000, 0, $"설치 파일을 복사하는 중… {Units.Gb(done)} / {Units.Gb(total)}"));
                    }
                });
                o.Flush(true);
            }
        }
        Log.Write($"복사 완료: {files.Count}개, {total} 바이트");
    }

    static async Task VerifyAsync(IsoImage img, string dst, List<IsoEntry> files, CancellationToken ct)
    {
        foreach (var f in files)
        {
            var fi = new FileInfo(Path.Combine(dst, f.Path));
            if (!fi.Exists || fi.Length != f.Size) throw new IOException("복사한 파일이 원본과 다릅니다: " + f.Path);
        }
        // the live image itself: archiso ships its sha512 next to it
        var sumEntry = files.First(f => f.Path.Equals(@"arch\x86_64\airootfs.sha512", StringComparison.OrdinalIgnoreCase));
        string want = img.ReadText(sumEntry).Split(' ', '\t', '\n')[0].Trim().ToLowerInvariant();
        string got = await Downloader.Sha256Async(Path.Combine(dst, @"arch\x86_64\airootfs.sfs"), null, ct, HashAlgorithmName.SHA512);
        if (want != got) throw new IOException("복사한 airootfs.sfs의 sha512가 ISO와 다릅니다. 디스크 오류일 수 있습니다.");
        Log.Write("airootfs.sfs sha512 확인: " + got);
    }

    void WriteAutoinstall(string dst, InstallPlan p)
    {
        string args = BootFiles.KernelArgs(p.Mode, p.Target);
        int patched = 0;
        string cfg = Path.Combine(dst, BootFiles.GrubCfgPath);
        if (File.Exists(cfg))
        {
            var (t, n) = BootFiles.PatchGrubCfg(File.ReadAllText(cfg, Encoding.UTF8), args);
            File.WriteAllText(cfg, t, new UTF8Encoding(false)); patched += n;
        }
        string entries = Path.Combine(dst, @"loader\entries");
        if (Directory.Exists(entries))
            foreach (var e in Directory.GetFiles(entries, "*.conf"))
            {
                var (t, n) = BootFiles.PatchLoaderEntry(File.ReadAllText(e, Encoding.UTF8), args);
                File.WriteAllText(e, t, new UTF8Encoding(false)); patched += n;
            }
        if (patched == 0) throw new InvalidDataException("ISO의 부팅 설정에서 DelayOS 시작 항목을 찾지 못했습니다.");
        File.WriteAllText(Path.Combine(dst, BootFiles.PlanFileName),
            BootFiles.PlanFile(p, J.StagingGuid, J.DiskGptGuid, AppInfo.Version, DateTime.UtcNow), new UTF8Encoding(false));
        Log.Write($"자동 설치 인수({patched}곳): {args}");
    }

    // ------------------------------------------------------------------------------------ boot entry
    static string Bcd(params string[] a)
    {
        var r = Proc.Run(Proc.Tool("bcdedit.exe"), a, 60_000);
        if (!r.Ok) throw new ToolException("bcdedit " + string.Join(" ", a) + " 실패: " + r.All);
        return r.Out;
    }

    void AddBootEntry()
    {
        J.BcdBackup = Path.Combine(Log.Dir, $"bcd-backup-{DateTime.Now:yyyyMMdd-HHmmss}");
        Bcd("/export", J.BcdBackup);
        J.Save();
        string outp = Bcd("/copy", "{bootmgr}", "/d", BootFiles.FirmwareEntryName);
        var m = Regex.Match(outp, @"\{[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\}");
        if (!m.Success) throw new ToolException("bcdedit가 새 항목의 GUID를 알려 주지 않았습니다: " + outp);
        J.BcdGuid = m.Value.ToLowerInvariant();
        J.Mark(Steps.BcdCreated);
        Bcd("/set", J.BcdGuid, "device", $"partition={J.StagingLetter}:");
        Bcd("/set", J.BcdGuid, "path", BootFiles.ShimPath);
        Bcd("/set", "{fwbootmgr}", "displayorder", J.BcdGuid, J.BootFirst ? "/addfirst" : "/addlast");
        Bcd("/set", "{fwbootmgr}", "bootsequence", J.BcdGuid);
        J.Mark(Steps.BootSequenceSet);
        string fw = Bcd("/enum", "{fwbootmgr}");
        if (!fw.Contains(J.BcdGuid, StringComparison.OrdinalIgnoreCase)) throw new ToolException("펌웨어 부팅 항목이 만들어지지 않았습니다.");
    }

    void HideStaging()
    {
        // no drive letter in Explorer from now on (the boot entry refers to the partition by its GUID)
        Proc.Ps($@"
$p = Get-Partition -DiskNumber {J.Plan!.DiskNumber} | Where-Object {{ $_.Guid -eq '{{{J.StagingGuid}}}' }}
if ($p.DriveLetter -and [int][char]$p.DriveLetter -ne 0) {{ Remove-PartitionAccessPath -DiskNumber $p.DiskNumber -PartitionNumber $p.PartitionNumber -AccessPath ($p.DriveLetter + ':\') }}
Set-Partition -DiskNumber $p.DiskNumber -PartitionNumber $p.PartitionNumber -NoDefaultDriveLetter $true", 60_000);
        J.StagingLetter = ""; J.Save();
    }

    void CreateResumeTask()
    {
        string exe = Environment.ProcessPath ?? throw new ToolException("실행 파일 위치를 알 수 없습니다.");
        string copy = Path.Combine(Log.Dir, "DelayOS-Setup.exe");
        if (!string.Equals(Path.GetFullPath(exe), Path.GetFullPath(copy), StringComparison.OrdinalIgnoreCase)) File.Copy(exe, copy, true);
        var r = Proc.Run(Proc.Tool("schtasks.exe"), new[] { "/Create", "/TN", TaskName, "/TR", $"\"{copy}\" --after-reboot", "/SC", "ONLOGON", "/RL", "HIGHEST", "/F" }, 60_000);
        if (!r.Ok) Log.Write("경고: 다시 시작 후 확인용 작업을 만들지 못했습니다 (설치에는 영향 없음)");
        else J.Mark(Steps.TaskCreated);
    }

    /// <summary>One more try after Windows started again: the same one-time boot entry.</summary>
    public static void RearmBoot(Journal j)
    {
        if (string.IsNullOrEmpty(j.BcdGuid)) throw new ToolException("부팅 항목 정보가 없습니다.");
        Bcd("/set", "{fwbootmgr}", "bootsequence", j.BcdGuid);
        Log.Write("다음 시작 때 DelayOS 설치 프로그램을 다시 엽니다");
    }

    // ------------------------------------------------------------------------------------ undo
    /// <summary>Undoes the recorded steps in reverse order. Returns what could not be undone.</summary>
    public static List<string> Rollback(Journal j)
    {
        Log.Write("=== 되돌리기: " + string.Join(", ", j.Done));
        var left = new List<string>();
        void Try(string step, string what, Action a)
        {
            if (!j.Has(step)) return;
            try { a(); j.Unmark(step); Log.Write("되돌림: " + what); }
            catch (Exception e) { Log.Error("되돌리기 " + what, e); left.Add(what); }
        }
        Try(Steps.TaskCreated, "확인용 예약 작업", () => Proc.Run(Proc.Tool("schtasks.exe"), new[] { "/Delete", "/TN", TaskName, "/F" }));
        Try(Steps.BootSequenceSet, "한 번 부팅 설정", () => Proc.Run(Proc.Tool("bcdedit.exe"), new[] { "/deletevalue", "{fwbootmgr}", "bootsequence" }));
        Try(Steps.BcdCreated, "부팅 항목 'DelayOS 설치'", () =>
        {
            Proc.Run(Proc.Tool("bcdedit.exe"), new[] { "/set", "{fwbootmgr}", "displayorder", j.BcdGuid, "/remove" });
            var r = Proc.Run(Proc.Tool("bcdedit.exe"), new[] { "/delete", j.BcdGuid });
            if (!r.Ok && Proc.Run(Proc.Tool("bcdedit.exe"), new[] { "/enum", j.BcdGuid }).Ok) throw new ToolException(r.All);
        });
        Try(Steps.FastStartupChanged, "빠른 시작 설정", () => Native.SetHiberboot(j.HiberbootOld));
        Try(Steps.BitLockerSuspended, "BitLocker 일시 중지", () =>
        {
            var r = Proc.Run(Proc.Tool("manage-bde.exe"), new[] { "-protectors", "-enable", Environment.GetEnvironmentVariable("SystemDrive") ?? "C:" }, 60_000);
            if (!r.Ok) throw new ToolException(r.All);
        });
        j.Unmark(Steps.FilesCopied);
        Try(Steps.StagingCreated, "설치 파일 파티션(DELAYSETUP)", () =>
        {
            // only the partition this app made: same GUID (if known) and exactly the planned place
            var p = j.Plan!;
            string match = j.StagingGuid.Length == 36
                ? $"$_.Guid -eq '{{{j.StagingGuid}}}'"
                : $"[int64]$_.Offset -eq {p.StagingOffset} -and [int64]$_.Size -eq {p.StagingSize} -and $_.GptType -eq '{GptTypes.BasicData}'";
            Proc.Ps(DiskRef(j) + $@"
$p = @(Get-Partition -DiskNumber $dn | Where-Object {{ {match} }})
if ($p.Count -gt 1) {{ throw 'more than one candidate' }}
$p = $p | Select-Object -First 1
if ($p) {{
  if ([int64]$p.Offset -ne {p.StagingOffset} -or [int64]$p.Size -ne {p.StagingSize}) {{ throw 'not the partition this app made' }}
  Remove-Partition -DiskNumber $p.DiskNumber -PartitionNumber $p.PartitionNumber -Confirm:$false
}}", 180_000);
        });
        Try(Steps.CShrunk, "C: 드라이브 크기", () =>
        {
            var p = j.Plan!;
            // the Windows partition is found by its place on the journal's disk, not by stored numbers.
            // After the lock: a resize that outlived the app (see ResizeLock) has ended. The storage
            // service may still be finishing one whose PowerShell was killed with the app, so a C: that
            // looks untouched is looked at once more a little later.
            Proc.Ps(ResizeLock + DiskRef(j) + $@"
function Get-C {{
  $c = @(Get-Partition -DiskNumber $dn | Where-Object {{ [int64]$_.Offset -eq {p.COffset} }})
  if ($c.Count -ne 1 -or -not $c[0].IsBoot) {{ throw 'C: is not where it was' }}
  $c[0]
}}
$p = Get-C
if ([int64]$p.Size -eq {p.COldSize}) {{ Start-Sleep -Seconds 8; $p = Get-C }}
if ([int64]$p.Size -lt {p.COldSize}) {{ Resize-Partition -DiskNumber $dn -PartitionNumber $p.PartitionNumber -Size {p.COldSize} }}
if ([int64](Get-C).Size -lt {p.COldSize}) {{ throw 'C: is still smaller than before' }}", 9_000_000);
        });
        j.Unmark(Steps.DiskInitialized); // an empty GPT disk stays an empty GPT disk
        j.Status = left.Count == 0 ? "rolled-back" : "failed";
        j.Save();
        if (left.Count == 0) Journal.Archive();
        Log.Write(left.Count == 0 ? "=== 모두 되돌렸습니다" : "=== 되돌리지 못한 것: " + string.Join(", ", left));
        return left;
    }

    // ------------------------------------------------------------------------------------ after the restart
    /// <summary>Windows started again: did DelayOS get installed (staging partition gone)?</summary>
    public static (bool Installed, bool StagingThere, string LinuxReport) CheckAfterReboot(Journal j)
    {
        var p = j.Plan!;
        string res = Proc.Ps(DiskRef(j) + $@"
$p = Get-Partition -DiskNumber $dn -ErrorAction SilentlyContinue | Where-Object {{ $_.Guid -eq '{{{j.StagingGuid}}}' }}
if (-not $p) {{ 'gone'; return }}
'there'
$t = $null
try {{
  $p | Add-PartitionAccessPath -AssignDriveLetter -ErrorAction Stop
  $l = (Get-Partition -DiskNumber $p.DiskNumber -PartitionNumber $p.PartitionNumber).DriveLetter
  $f = ($l + ':\delayos-autoinstall-result.txt')
  if (Test-Path $f) {{ Get-Content -Raw -Encoding UTF8 $f }}
  Remove-PartitionAccessPath -DiskNumber $p.DiskNumber -PartitionNumber $p.PartitionNumber -AccessPath ($l + ':\')
}} catch {{ }}", 120_000);
        var lines = res.Split('\n');
        bool gone = lines[0].Trim() == "gone";
        return (gone, !gone, string.Join("\n", lines.Skip(1)).Trim());
    }

    public static void FinishInstalled(Journal j)
    {
        Proc.Run(Proc.Tool("schtasks.exe"), new[] { "/Delete", "/TN", TaskName, "/F" });
        if (!string.IsNullOrEmpty(j.BcdGuid))
        {
            // delay-autoinstall removed the firmware variable; drop the BCD object too
            Proc.Run(Proc.Tool("bcdedit.exe"), new[] { "/set", "{fwbootmgr}", "displayorder", j.BcdGuid, "/remove" });
            Proc.Run(Proc.Tool("bcdedit.exe"), new[] { "/delete", j.BcdGuid });
        }
        if (j.Has(Steps.FastStartupChanged)) Log.Write("빠른 시작은 꺼진 채로 둡니다 (DelayOS와 함께 쓸 때 권장)");
        // the downloaded ISO (about 5 GB on C:) is not needed any more
        try { var dl = Path.Combine(Log.Dir, "download"); if (Directory.Exists(dl)) Directory.Delete(dl, true); } catch (Exception e) { Log.Error("내려받은 ISO 지우기", e); }
        j.Status = "installed"; j.Save(); Journal.Archive();
    }

    // ------------------------------------------------------------------------------------ demo
    async Task DemoAsync(CancellationToken ct)
    {
        string[] s = { "ISO 파일을 확인하는 중…", "C: 드라이브를 줄이는 중…", "설치 파일용 파티션(DELAYSETUP)을 만드는 중…", "설치 파일을 복사하는 중…", "자동 설치를 설정하는 중…" };
        for (int i = 0; i <= 100; i++)
        {
            ct.ThrowIfCancellationRequested();
            Say(s[Math.Min(s.Length - 1, i / 21)] + " (데모)", i / 100.0);
            await Task.Delay(40, ct);
        }
    }
}
