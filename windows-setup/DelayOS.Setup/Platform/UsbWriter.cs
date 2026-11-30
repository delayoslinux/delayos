// "USB 만들기": the ISO written as an image to a USB/SD device (like dd / Rufus "DD 이미지 모드",
// docs/secure-boot.md). The target is checked again right before writing (still USB, same device,
// not a Windows disk); its volumes are locked and dismounted, the end of the device is cleared
// (stale backup GPT), the image is written unbuffered and read back for a sha256 comparison.
using System;
using System.ComponentModel;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.Win32.SafeHandles;
using DelayOS.Setup.Core;

namespace DelayOS.Setup.Platform;

public static class UsbWriter
{
    const uint GENERIC_READ = 0x80000000, GENERIC_WRITE = 0x40000000, FILE_SHARE_RW = 3, OPEN_EXISTING = 3;
    const uint FILE_FLAG_NO_BUFFERING = 0x20000000, FILE_FLAG_WRITE_THROUGH = 0x80000000;
    const uint FSCTL_LOCK_VOLUME = 0x00090018, FSCTL_DISMOUNT_VOLUME = 0x00090020, IOCTL_DISK_UPDATE_PROPERTIES = 0x00070140;

    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern SafeFileHandle CreateFile(string name, uint access, uint share, IntPtr sec, uint disp, uint flags, IntPtr tmpl);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool DeviceIoControl(SafeFileHandle h, uint code, IntPtr inBuf, uint inSize, IntPtr outBuf, uint outSize, out uint ret, IntPtr ov);

    public static async Task WriteAsync(string iso, DiskInfo chosen, string isoSha256, IProgress<Progress> progress, CancellationToken ct, bool demo)
    {
        long isoLen = new FileInfo(iso).Length;
        if (demo)
        {
            for (int i = 0; i <= 100; i++) { ct.ThrowIfCancellationRequested(); progress.Report(new Progress(i, 100, 0, i < 80 ? "USB에 쓰는 중… (데모)" : "쓴 내용을 확인하는 중… (데모)")); await Task.Delay(40, ct); }
            return;
        }
        // ---- the device must still be the one the user confirmed, and still a USB device
        var now = Probe.Read().Disks.FirstOrDefault(d => d.Number == chosen.Number);
        if (now == null || now.UniqueId != chosen.UniqueId || now.Size != chosen.Size)
            throw new ToolException("고른 USB 장치가 바뀌었거나 분리되었습니다. 다시 고르세요.");
        var (ok, why) = UsbRules.Check(now, isoLen);
        if (!ok) throw new ToolException("이 장치에는 쓸 수 없습니다: " + why);
        Log.Write($"=== USB 만들기: {iso} -> 디스크 {now.Number} {now.FriendlyName} ({now.Size} 바이트, {now.BusType})");

        // ---- lock and dismount its volumes (kept locked until the end)
        var locks = new System.Collections.Generic.List<SafeFileHandle>();
        try
        {
            foreach (var p in now.Partitions.Where(p => p.DriveLetter.Length == 1))
            {
                var h = CreateFile($@"\\.\{p.DriveLetter}:", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_RW, IntPtr.Zero, OPEN_EXISTING, 0, IntPtr.Zero);
                if (h.IsInvalid) throw new Win32Exception(Marshal.GetLastWin32Error(), $"{p.DriveLetter}: 를 열지 못했습니다");
                if (!DeviceIoControl(h, FSCTL_LOCK_VOLUME, IntPtr.Zero, 0, IntPtr.Zero, 0, out _, IntPtr.Zero))
                    throw new ToolException($"{p.DriveLetter}: 드라이브를 쓰는 프로그램이 있습니다. 탐색기 창 등을 닫고 다시 시도하세요.");
                DeviceIoControl(h, FSCTL_DISMOUNT_VOLUME, IntPtr.Zero, 0, IntPtr.Zero, 0, out _, IntPtr.Zero);
                locks.Add(h);
                Log.Write($"{p.DriveLetter}: 잠금 및 분리");
            }

            using var disk = CreateFile($@"\\.\PhysicalDrive{now.Number}", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_RW, IntPtr.Zero, OPEN_EXISTING,
                                        FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH, IntPtr.Zero);
            if (disk.IsInvalid) throw new Win32Exception(Marshal.GetLastWin32Error(), "USB 장치를 열지 못했습니다");
            int ss = Math.Max(512, now.LogicalSectorSize);
            const int Chunk = 4 << 20;
            using var fs = new FileStream(disk, FileAccess.ReadWrite, 0, false);
            var buf = AlignedBuffer.Rent(Chunk);
            try
            {
                // stale GPT backup at the end of the device would contradict the image's partition table
                long tail = Units.AlignDown(now.Size - Units.MiB, ss);
                Array.Clear(buf.Array, 0, (int)Units.MiB);
                fs.Position = tail; fs.Write(buf.Span(0, (int)Units.MiB));

                using var hash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
                await using var src = new FileStream(iso, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 20, true);
                long done = 0;
                var sw = System.Diagnostics.Stopwatch.StartNew();
                fs.Position = 0;
                while (done < isoLen)
                {
                    ct.ThrowIfCancellationRequested();
                    int want = (int)Math.Min(Chunk, isoLen - done), got = 0;
                    while (got < want) { int n = await src.ReadAsync(buf.Memory(got, want - got), ct); if (n == 0) break; got += n; }
                    if (got != want) throw new IOException("ISO 파일을 끝까지 읽지 못했습니다.");
                    int padded = (int)Units.AlignUp(got, ss);
                    if (padded > got) Array.Clear(buf.Array, buf.Offset + got, padded - got);
                    fs.Write(buf.Span(0, padded));
                    done += got;
                    if (sw.ElapsedMilliseconds > 300) { sw.Restart(); progress.Report(new Progress(done, isoLen * 2, 0, $"USB에 쓰는 중… {Units.Gb(done)} / {Units.Gb(isoLen)}")); }
                }
                fs.Flush(true);
                Log.Write("쓰기 완료, 읽어서 확인합니다");

                // ---- read back
                fs.Position = 0; done = 0;
                while (done < isoLen)
                {
                    ct.ThrowIfCancellationRequested();
                    int want = (int)Math.Min(Chunk, Units.AlignUp(isoLen - done, ss));
                    int n = fs.Read(buf.Span(0, want));
                    if (n <= 0) throw new IOException("USB에서 읽지 못했습니다.");
                    int use = (int)Math.Min(n, isoLen - done);
                    hash.AppendData(buf.Array, buf.Offset, use);
                    done += use;
                    if (sw.ElapsedMilliseconds > 300) { sw.Restart(); progress.Report(new Progress(isoLen + done, isoLen * 2, 0, $"쓴 내용을 확인하는 중… {Units.Gb(done)} / {Units.Gb(isoLen)}")); }
                }
                string sum = Convert.ToHexString(hash.GetHashAndReset()).ToLowerInvariant();
                Log.Write($"USB에서 읽은 sha256: {sum}");
                if (!string.IsNullOrEmpty(isoSha256) && sum != isoSha256)
                    throw new IOException("USB에서 다시 읽은 내용이 ISO와 다릅니다. USB 장치가 불량일 수 있습니다.");
            }
            finally { AlignedBuffer.Return(buf); }
            DeviceIoControl(disk, IOCTL_DISK_UPDATE_PROPERTIES, IntPtr.Zero, 0, IntPtr.Zero, 0, out _, IntPtr.Zero);
        }
        finally
        {
            foreach (var h in locks) h.Dispose();
        }
        try { Proc.Ps($"Update-Disk -Number {now.Number}", 60_000); } catch (Exception e) { Log.Error("Update-Disk", e); }
        Log.Write("=== USB 만들기 완료");
    }
}

/// <summary>A buffer aligned to 4096 bytes (unbuffered device I/O needs sector-aligned memory).</summary>
sealed class AlignedBuffer
{
    public byte[] Array = System.Array.Empty<byte>();
    public int Offset;
    GCHandle _h;
    public static AlignedBuffer Rent(int size)
    {
        var b = new AlignedBuffer { Array = new byte[size + 4096] };
        b._h = GCHandle.Alloc(b.Array, GCHandleType.Pinned);
        long addr = b._h.AddrOfPinnedObject().ToInt64();
        b.Offset = (int)((4096 - addr % 4096) % 4096);
        return b;
    }
    public static void Return(AlignedBuffer b) { if (b._h.IsAllocated) b._h.Free(); }
    public Span<byte> Span(int start, int len) => Array.AsSpan(Offset + start, len);
    public Memory<byte> Memory(int start, int len) => Array.AsMemory(Offset + start, len);
}
