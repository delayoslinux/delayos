// Planning logic tests on mock disks: sizes, which disks may be chosen, the layout invariants, the
// boot file patches and the plan file that delay-autoinstall reads.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using DelayOS.Setup.Core;
using DelayOS.Setup.Platform;

static class Tests
{
    const long MiB = Units.MiB, GiB = Units.GiB;
    static int _pass, _fail;
    static string _cur = "";

    static void Ok(bool cond, string what)
    {
        if (cond) _pass++;
        else { _fail++; Console.WriteLine($"  FAIL [{_cur}] {what}"); }
    }
    static void Eq<T>(T want, T got, string what) => Ok(EqualityComparer<T>.Default.Equals(want, got), $"{what}: want {want}, got {got}");
    static void Throws<E>(Action a, string what) where E : Exception
    {
        try { a(); Ok(false, what + " (no exception)"); }
        catch (E) { Ok(true, what); }
    }

    static int Main()
    {
        var tests = typeof(Tests).GetMethods(System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Static)
                                 .Where(m => m.Name.StartsWith("T_")).OrderBy(m => m.Name).ToList();
        foreach (var t in tests)
        {
            _cur = t.Name;
            int before = _fail;
            try { t.Invoke(null, null); }
            catch (Exception e) { _fail++; Console.WriteLine($"  FAIL [{_cur}] threw {e.InnerException?.GetType().Name}: {e.InnerException?.Message}"); }
            Console.WriteLine($"{(_fail == before ? "ok  " : "FAIL")} {t.Name}");
        }
        Console.WriteLine($"\n{_pass} checks passed, {_fail} failed, {tests.Count} tests");
        return _fail == 0 ? 0 : 1;
    }

    static DiskInfo Gpt(int n, long size, params (long Off, long Size)[] parts)
    {
        var d = new DiskInfo { Number = n, Size = size, PartitionStyle = "GPT", BusType = "SATA", UniqueId = "u" + n, Guid = "{00000000-0000-4000-8000-00000000000" + n + "}" };
        int i = 1;
        foreach (var (o, s) in parts) d.Partitions.Add(new PartInfo { Number = i++, Offset = o, Size = s, GptType = GptTypes.BasicData });
        return d;
    }

    // ------------------------------------------------------------------ sizes
    static void T_01_StagingSize()
    {
        long iso = 5_284_364_288; // delayos-2026.11.30-x86_64.iso
        long s = Planner.StagingFor(iso);
        Ok(s >= iso + 128 * MiB, "staging holds the ISO + 128 MiB");
        Eq(0L, s % (64 * MiB), "64 MiB aligned");
        Ok(s < iso + GiB / 2, "not wasteful");
        Eq(1 * GiB, Planner.StagingFor(100 * MiB), "at least 1 GiB");
        Eq(30 * GiB, Planner.StagingFor(40 * GiB), "FAT32 limit");
        Eq(Planner.StagingFor(Planner.EstimatedIso), Planner.StagingFor(0), "unknown size = estimate");
    }

    static void T_02_FreeRegions()
    {
        var d = Gpt(5, 100 * GiB, (1 * MiB, 10 * GiB), (20 * GiB, 10 * GiB));
        var r = Planner.FreeRegions(d);
        Eq(2, r.Count, "two gaps");
        Eq(new Region(1 * MiB + 10 * GiB, 20 * GiB), r[0], "gap between partitions");
        Eq(new Region(30 * GiB, 100 * GiB - MiB), r[1], "gap at the end (backup GPT kept free)");
        Eq(r[1], Planner.LargestFree(d)!.Value, "largest");
        var tiny = Gpt(6, 10 * GiB, (1 * MiB, 10 * GiB - 1 * MiB - 8 * MiB));
        Eq(0, Planner.FreeRegions(tiny).Count, "gaps under 16 MiB are ignored");
        var unaligned = Gpt(7, 50 * GiB, (1 * MiB, 10 * GiB + 4096));
        Eq(10 * GiB + 2 * MiB, Planner.FreeRegions(unaligned)[0].Start, "start aligned up to MiB");
        var mock = MockSystem.Facts();
        Eq(0, Planner.FreeRegions(mock.Disks[0]).Count, "mock system disk is full");
        Eq(0, Planner.FreeRegions(mock.Disks[2]).Count, "mock data disk is full");
    }

    static void T_03_BesideWindowsLimits()
    {
        var f = MockSystem.Facts();
        var lim = Planner.BesideWindows(f, InstallMode.Full, Planner.EstimatedIso);
        Ok(lim.Possible, "possible on the mock PC: " + lim.Reason);
        Eq(Planner.MinFull, lim.Min, "min full");
        Eq(Planner.DefaultFull, lim.Default, "default full");
        long reserve = Planner.WinReserve(f.C!);
        Ok(f.C!.FsFree - lim.Max - lim.Staging >= reserve, "max keeps the Windows reserve free");
        Ok(f.C.PartSize - lim.Max - lim.Staging >= f.C.SupportedMin + Planner.ShrinkSafety, "max stays above SizeMin + safety");
        Eq(0L, lim.Max % GiB, "max in whole GB");
        var min = Planner.BesideWindows(f, InstallMode.Minimal, Planner.EstimatedIso);
        Eq(Planner.MinMinimal, min.Min, "min minimal");
        Eq(Planner.DefaultMinimal, min.Default, "default minimal");
    }

    static void T_04_BesideWindowsRefusals()
    {
        var f = MockSystem.Facts(); f.C!.FsFree = 40 * GiB;
        var lim = Planner.BesideWindows(f, InstallMode.Full, Planner.EstimatedIso);
        Ok(!lim.Possible && lim.Reason.Contains("빈 공간"), "too little free space: " + lim.Reason);

        f = MockSystem.Facts(); f.C!.SupportedMin = f.C.PartSize - 20 * GiB;
        lim = Planner.BesideWindows(f, InstallMode.Full, Planner.EstimatedIso);
        Ok(!lim.Possible && lim.Reason.Contains("줄일 수 있다고"), "SizeMin blocks the shrink: " + lim.Reason);

        f = MockSystem.Facts(); f.C!.SupportedMin = f.C.PartSize - 30 * GiB;
        var tight = Planner.BesideWindows(f, InstallMode.Minimal, Planner.EstimatedIso);
        Ok(tight.Possible && tight.Max == 23 * GiB, "30 GB shrinkable: max 23 GB (30 - 1 safety - 5.8 staging): " + tight.Max);
        f.C.SupportedMin = f.C.PartSize - 25 * GiB;
        Ok(!Planner.BesideWindows(f, InstallMode.Full, Planner.EstimatedIso).Possible, "25 GB shrinkable: full (min 20 GB + 5.8 staging + 1 safety) does not fit");
        Ok(Planner.BesideWindows(f, InstallMode.Minimal, Planner.EstimatedIso).Possible, "25 GB shrinkable: minimal (min 15 GB) fits");

        f = MockSystem.Facts(); f.IsUefi = false;
        Ok(!Planner.BesideWindows(f, InstallMode.Full, 0).Possible, "BIOS PC refused");
        f = MockSystem.Facts(); f.Disks[0].PartitionStyle = "MBR";
        Ok(!Planner.BesideWindows(f, InstallMode.Full, 0).Possible, "MBR system disk refused");
        f = MockSystem.Facts(); f.EspFree = 10 * MiB;
        Ok(!Planner.BesideWindows(f, InstallMode.Full, 0).Possible, "full ESP refused");
        f = MockSystem.Facts(); f.C!.FileSystem = "ReFS";
        Ok(!Planner.BesideWindows(f, InstallMode.Full, 0).Possible, "non-NTFS C: refused");
        f = MockSystem.Facts(); f.Is64Bit = false;
        Ok(Planner.PcProblem(f) != null, "32-bit Windows refused");
    }

    static void T_05_PlanBesideWindows()
    {
        var f = MockSystem.Facts();
        var c = f.C!;
        long iso = 5_284_364_288;
        var p = Planner.PlanBesideWindows(f, InstallMode.Full, 100 * GiB, iso);
        Eq(TargetKind.BesideWindows, p.Target, "target");
        Eq(0, p.DiskNumber, "system disk");
        Eq(c.PartSize, p.COldSize, "old size");
        Eq(Planner.StagingFor(iso), p.StagingSize, "staging size");
        Eq(p.StagingOffset, p.RootEnd, "root ends where staging starts");
        Ok(p.StagingOffset + p.StagingSize <= c.Offset + c.PartSize, "staging inside the freed space");
        Eq(c.Offset + p.CNewSize, p.RootStart, "root starts where C: ends");
        Ok(p.RootBytes >= 100 * GiB - MiB && p.RootBytes <= 100 * GiB + MiB, "root is the chosen size: " + p.RootBytes);
        Ok(p.ShrinkBytes <= 100 * GiB + p.StagingSize + MiB, "shrink = DelayOS + staging");
        var winre = f.Disks[0].Partitions.First(x => GptTypes.Is(x.GptType, GptTypes.WinRecovery));
        Ok(p.StagingOffset + p.StagingSize <= winre.Offset, "Windows recovery partition after C: untouched");
        Eq(0L, p.CNewSize % MiB, "new C: size aligned");
        Eq(p.RootBytes + p.StagingSize, p.FinalDelayBytes, "final size after merge");
        Throws<PlanException>(() => Planner.PlanBesideWindows(f, InstallMode.Full, 10 * GiB, iso), "below the minimum");
        Throws<PlanException>(() => Planner.PlanBesideWindows(f, InstallMode.Full, 2000 * GiB, iso), "above the maximum");
    }

    static void T_06_ValidateCatchesChanges()
    {
        var f = MockSystem.Facts();
        var p = Planner.PlanBesideWindows(f, InstallMode.Full, 60 * GiB, 0);
        Planner.Validate(p, f);
        var g = MockSystem.Facts(); g.C!.PartSize -= 4096;
        Throws<PlanException>(() => Planner.Validate(p, g), "C: changed after planning");
        var h = MockSystem.Facts();
        h.Disks[0].Partitions.Add(new PartInfo { Number = 9, Offset = p.RootStart + GiB, Size = GiB });
        Throws<PlanException>(() => Planner.Validate(p, h), "a partition appeared inside the new space");
        var k = MockSystem.Facts(); k.C!.SupportedMin = k.C.PartSize - 10 * GiB;
        Throws<PlanException>(() => Planner.Validate(p, k), "Windows now allows less shrinking");
        var m = MockSystem.Facts(); m.C!.FsFree = 70 * GiB;
        Throws<PlanException>(() => Planner.Validate(p, m), "free space used up since planning");
        var bad = Planner.PlanBesideWindows(f, InstallMode.Full, 60 * GiB, 0); bad.RootEnd -= MiB;
        Throws<PlanException>(() => Planner.Validate(bad, f), "root not adjacent to staging");
    }

    static void T_07_OtherDisks()
    {
        var f = MockSystem.Facts();
        var list = Planner.OtherDisks(f, InstallMode.Full, 0);
        Eq(4, list.Count, "all disks listed");
        Ok(!list[0].Eligible && list[0].Reason.Contains("Windows"), "Windows disk never offered: " + list[0].Reason);
        Ok(list[1].Eligible && list[1].Disk.IsRaw, "empty RAW SSD offered");
        Ok(!list[2].Eligible, "full data disk not offered (partitions are never deleted): " + list[2].Reason);
        Ok(!list[3].Eligible && list[3].Reason.Contains("USB"), "USB stick not offered: " + list[3].Reason);

        var withFree = Gpt(4, 1000 * GiB, (1 * MiB, 16 * MiB), (17 * MiB, 400 * GiB));
        f.Disks.Add(withFree);
        var ch = Planner.OtherDisks(f, InstallMode.Full, 0).First(x => x.Disk.Number == 4);
        Ok(ch.Eligible, "data disk with 600 GB unallocated offered");
        var p = Planner.PlanOtherDisk(f, InstallMode.Full, 4, 0);
        Ok(!p.InitializeDisk, "no initialisation of a GPT disk");
        Ok(p.RootStart >= 17 * MiB + 400 * GiB, "after the existing partition");
        Eq(p.StagingOffset, p.RootEnd, "staging right after DelayOS");
        Ok(p.StagingOffset + p.StagingSize <= 1000 * GiB - MiB, "staging before the backup GPT");

        var sys2 = Gpt(8, 500 * GiB, (1 * MiB, 100 * MiB)); sys2.Partitions[0].GptType = GptTypes.WinRecovery;
        f.Disks.Add(sys2);
        Ok(!Planner.OtherDisks(f, InstallMode.Full, 0).First(x => x.Disk.Number == 8).Eligible, "disk with a Windows recovery partition not offered");
        var mbr = new DiskInfo { Number = 9, Size = 500 * GiB, PartitionStyle = "MBR", BusType = "SATA" };
        f.Disks.Add(mbr);
        Ok(!Planner.OtherDisks(f, InstallMode.Full, 0).First(x => x.Disk.Number == 9).Eligible, "MBR disk not offered");
        Throws<PlanException>(() => Planner.PlanOtherDisk(f, InstallMode.Full, 0, 0), "planning on the Windows disk throws");
        Throws<PlanException>(() => Planner.PlanOtherDisk(f, InstallMode.Full, 3, 0), "planning on the USB stick throws");
    }

    static void T_08_PlanRawDisk()
    {
        var f = MockSystem.Facts();
        var p = Planner.PlanOtherDisk(f, InstallMode.Minimal, 1, 0);
        Ok(p.InitializeDisk, "RAW disk gets initialised");
        Eq(InstallMode.Minimal, p.Mode, "mode kept");
        Ok(p.RootStart >= 129 * MiB, "room for an MSR Windows may create");
        Ok(p.RootBytes > 400 * GiB, "nearly the whole disk");
        var t = MockSystem.Facts(); t.Disks[1].Partitions.Add(new PartInfo { Number = 1, Offset = MiB, Size = GiB });
        Throws<PlanException>(() => Planner.Validate(p, t), "RAW plan refused once the disk has a partition");
    }

    // ------------------------------------------------------------------ boot files
    static void T_10_PatchGrubCfg()
    {
        string cfg = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "fixtures", "iso-EFI-DelayOS-grub.cfg"));
        string args = BootFiles.KernelArgs(InstallMode.Minimal, TargetKind.BesideWindows);
        Eq("delay.autoinstall=1 delay.autoinstall.mode=minimal delay.autoinstall.target=beside-windows delay.autoinstall.lang=ko_KR.UTF-8 systemd.wants=delay-autoinstall.service", args, "kernel args");
        var (t, n) = BootFiles.PatchGrubCfg(cfg, args);
        Eq(1, n, "one live entry patched");
        var line = t.Split('\n').Single(l => l.TrimStart().StartsWith("linux "));
        Ok(line.TrimEnd().EndsWith(args), "args at the end of the linux line");
        Ok(line.Contains("archisosearchuuid=${ARCHISO_UUID}") && line.Contains("copytoram=n"), "original options kept");
        var (t2, n2) = BootFiles.PatchGrubCfg(t, args);
        Eq(t, t2, "patching twice changes nothing");
        Eq(1, n2, "still counted");
        Eq(cfg.Split('\n').Length, t.Split('\n').Length, "no lines added or lost");
        var (_, n3) = BootFiles.PatchGrubCfg("menuentry x {\n linux /vmlinuz root=/dev/sda1\n}", args);
        Eq(0, n3, "a non-live grub.cfg is not touched");
        var crlf = cfg.Replace("\n", "\r\n");
        var (t4, n4) = BootFiles.PatchGrubCfg(crlf, args);
        Ok(n4 == 1 && t4.Contains("\r\n") && !t4.Replace("\r\n", "").Contains('\n'), "CRLF kept");
    }

    static void T_11_PatchLoaderEntry()
    {
        string e = "title    Arch Linux install medium (x86_64, UEFI)\nlinux    /arch/boot/x86_64/vmlinuz-linux\noptions  archisobasedir=arch archisosearchuuid=2026-11-30-07-08-08-00\n";
        var (t, n) = BootFiles.PatchLoaderEntry(e, "delay.autoinstall=1");
        Eq(1, n, "options line patched");
        Ok(t.Contains("archisosearchuuid=2026-11-30-07-08-08-00 delay.autoinstall=1"), "appended");
    }

    static void T_12_PlanFile()
    {
        var f = MockSystem.Facts();
        var p = Planner.PlanBesideWindows(f, InstallMode.Full, 80 * GiB, 5_284_364_288);
        string txt = BootFiles.PlanFile(p, "{A1B2C3D4-0000-4000-8000-0000000000AA}", "{9A1C2F4E-0000-4000-8000-00000000D150}", "1.0.0", new DateTime(2026, 11, 30, 7, 0, 0, DateTimeKind.Utc));
        Ok(txt.All(ch => ch < 128 || char.IsLetter(ch) || ch == '\n'), "plan file is plain text");
        Ok(!txt.Contains('\r'), "LF line ends (read by bash/python on Linux)");
        var kv = BootFiles.ParsePlan(txt);
        Eq("1", kv["DELAYOS_AUTOINSTALL"], "marker");
        Eq("full", kv["MODE"], "mode");
        Eq("beside-windows", kv["TARGET"], "target");
        Eq("a1b2c3d4-0000-4000-8000-0000000000aa", kv["STAGING_PARTUUID"], "staging PARTUUID lower case, no braces");
        Eq("9a1c2f4e-0000-4000-8000-00000000d150", kv["DISK_GUID"], "disk GUID");
        Eq(p.RootStart.ToString(), kv["ROOT_START"], "root start");
        Eq(p.RootEnd.ToString(), kv["ROOT_END"], "root end");
        Eq(p.StagingOffset.ToString(), kv["STAGING_OFFSET"], "staging offset");
        Eq(p.RootBytes.ToString(), kv["ROOT_MIN_BYTES"], "root bytes");
        Eq("ko_KR.UTF-8", kv["LANG"], "lang");
        Eq("Asia/Seoul", kv["TIMEZONE"], "timezone");
        Eq("2026-11-30T07:00:00Z", kv["CREATED"], "time stamp");
    }

    static void T_13_Checksums()
    {
        string h = new string('a', 64), g = new string('b', 64);
        Eq(h, Checksums.Find($"{h}  delayos-x86_64.iso\n", "delayos-x86_64.iso"), "sha256sum format");
        Eq(h, Checksums.Find($"{g}  other.iso\n{h} *delayos-x86_64.iso\n", "delayos-x86_64.iso"), "binary marker, several entries");
        Eq(h, Checksums.Find($"SHA256 (delayos-x86_64.iso) = {h.ToUpperInvariant()}", "delayos-x86_64.iso"), "BSD format, upper case");
        Eq(h, Checksums.Find(h + "\r\n", "x.iso"), "a lone hash");
        Eq(h, Checksums.Find($"{h}  delayos-2026.11.30-x86_64.iso", "delayos-x86_64.iso"), "single entry with another name (build.sh writes the dated name)");
        Eq(null, Checksums.Find($"{g}  a.iso\n{h}  b.iso", "c.iso"), "no match among several");
        Eq(null, Checksums.Find("<html>404</html>", "c.iso"), "an error page is no checksum");
    }

    static void T_13_DownloadSource()
    {
        var empty = Path.Combine(Path.GetTempPath(), Guid.NewGuid().ToString());
        var cfg = SetupConfig.Load(empty, empty, Array.Empty<string>());
        Eq("delayos-2026.12.24-global-7.4-gaming-x86_64.iso", cfg.IsoFileName, "published ISO");
        Eq("https://github.com/delayoslinux/delayos/releases/download/v2026.12.24-beta/" + cfg.IsoFileName, cfg.IsoUrl, "release host");
        Eq(cfg.IsoUrl + ".sha256", cfg.Sha256Url, "matching sidecar");
        const string url = "https://example.org/custom.iso";
        var custom = SetupConfig.Load(empty, empty, new[] { "--iso-url", url, "--sha256-url", url + ".sha256" });
        Eq(url, custom.IsoUrl, "custom ISO");
        Eq(url + ".sha256", custom.Sha256Url, "custom hash");
        Throws<InvalidDataException>(() => SetupConfig.Load(empty, empty, new[] { "--sha256-url", "http://example.org/test" }), "reject HTTP");
    }

    static void T_14_UsbRules()
    {
        var f = MockSystem.Facts();
        long iso = 5_284_364_288;
        var c = UsbRules.Candidates(f.Disks, iso);
        Eq(1, c.Count, "only the USB stick");
        Eq(3, c[0].Number, "disk 3");
        var small = new DiskInfo { Number = 7, Size = 4 * GiB, BusType = "USB" };
        Ok(!UsbRules.Check(small, iso).Ok, "4 GB stick too small");
        var nvme = new DiskInfo { Number = 8, Size = 64 * GiB, BusType = "NVMe" };
        Ok(!UsbRules.Check(nvme, iso).Ok, "NVMe never");
        var usbWin = new DiskInfo { Number = 9, Size = 64 * GiB, BusType = "USB", IsBoot = true };
        Ok(!UsbRules.Check(usbWin, iso).Ok, "Windows To Go disk never");
        var big = new DiskInfo { Number = 10, Size = 4096 * GiB, BusType = "USB" };
        Ok(!UsbRules.Check(big, iso).Ok, "4 TB USB disk is not a stick");
        var sd = new DiskInfo { Number = 11, Size = 32 * GiB, BusType = "SD" };
        Ok(UsbRules.Check(sd, iso).Ok, "SD card allowed");
    }

    /// <summary>The real DelayOS ISO (set DELAYOS_TEST_ISO): Rock Ridge names, exactly what Windows' CDFS cannot show.</summary>
    static void T_16_IsoImageRockRidge()
    {
        string? iso = Environment.GetEnvironmentVariable("DELAYOS_TEST_ISO");
        if (string.IsNullOrEmpty(iso) || !File.Exists(iso)) { Console.WriteLine("  (skipped: DELAYOS_TEST_ISO not set)"); return; }
        using var img = IsoImage.Open(iso);
        Eq("rockridge", img.NameSource, "names from Rock Ridge");
        foreach (var p in new[] { @"arch\boot\x86_64\vmlinuz-linux-delayos", @"arch\boot\x86_64\initramfs-linux-delayos.img", @"arch\x86_64\airootfs.sfs",
                                  @"EFI\BOOT\BOOTx64.EFI", @"EFI\DelayOS\grub.cfg", "delayos-general-ca.cer" })
            Ok(img.Find(p) != null, "has " + p);
        Ok(img.Files.Any(f => System.Text.RegularExpressions.Regex.IsMatch(f.Path, @"^boot\\\d{4}-\d\d-\d\d-\d\d-\d\d-\d\d-\d\d\.uuid$")), "the marker file keeps its dashes (GRUB search --file)");
        Ok(!img.Files.Any(f => f.Path.Contains(';') || f.Path.Contains("rr_moved")), "no ISO 9660 version suffixes or relocation dirs");
        long total = img.Files.Sum(f => f.Size);
        long bytes = new FileInfo(iso).Length;
        // Test the extents and the actual payload. A fixed minimum fails on smaller releases.
        Ok(total > 0 && total < bytes && total <= Planner.StagingFor(bytes), "payload fits staging: " + total);
        Ok(img.Files.All(f => f.Size == f.Extents.Sum(e => e.Length) &&
           f.Extents.All(e => e.Lba >= 0 && e.Length >= 0 && e.Lba * 2048 + e.Length <= bytes)),
           "all extents account for file sizes and fit the ISO");
        Ok(img.Find(@"delayos\pkgs\delayos-medium.db")?.Size > 0 &&
           img.Find(@"delayos\pkgs\install.list")?.Size > 0, "offline package database and install list");
        string cfg = img.ReadText(img.Find(@"EFI\DelayOS\grub.cfg")!);
        // The signed release has normal, safe graphics and alternate language entries.
        const string args = "delay.autoinstall=1";
        var live = cfg.Split('\n').Where(l => l.Contains("/arch/boot/x86_64/vmlinuz-linux-delayos")).ToArray();
        Ok(live.Length >= 3, "normal, safe and alternate language boot entries");
        var patched = BootFiles.PatchGrubCfg(cfg, args);
        Eq(live.Length, patched.Count, "all live entries are patchable");
        Eq(live.Length, patched.Text.Split('\n').Count(l => l.TrimEnd().EndsWith(args)), "one argument per live entry");
        Eq(patched.Text, BootFiles.PatchGrubCfg(patched.Text, args).Text, "second patch is a no-op");
        var sfs = img.Find(@"arch\x86_64\airootfs.sfs")!;
        using var fs = new FileStream(iso, FileMode.Open, FileAccess.Read);
        var head = new byte[4]; fs.Position = sfs.Extents[0].Lba * 2048; fs.ReadExactly(head);
        Eq("hsqs", System.Text.Encoding.ASCII.GetString(head), "airootfs.sfs extent points at the squashfs");
    }

    static void T_15_Units()
    {
        Eq("80 GB", Units.Gb(80 * GiB), "whole GB");
        Eq("5.8 GB", Units.Gb(5952L * MiB), "one decimal");
        Eq("100 MB", Units.Gb(100 * MiB), "MB");
        Ok(GptTypes.Is("{C12A7328-F81F-11D2-BA4B-00A0C93EC93B}", GptTypes.Esp), "GUID compare ignores case and braces");
    }
}
