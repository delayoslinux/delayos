// Reads the file tree of an ISO 9660 image directly (no Mount-DiskImage).
//
// Why: the DelayOS ISO (mkarchiso + xorriso) has Rock Ridge names but no Joliet tree. Windows'
// own CD file system (CDFS) only knows ISO 9660 and Joliet, so a mounted DelayOS ISO shows
// "ARCH\BOOT\X86_64\VMLINUZ_LINUX_DELAYOS" instead of "arch/boot/x86_64/vmlinuz-linux-delayos"
// (found on the Windows 11 test VM). archiso and GRUB look the files up by their real names, so
// the names must come from Rock Ridge (NM entries), like Rufus does. Joliet is used when there is
// no Rock Ridge, plain ISO 9660 names (";1" removed) as the last resort.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;

namespace DelayOS.Setup.Core;

public sealed class IsoEntry
{
    public string Path { get; init; } = "";          // relative, '\' separated
    public long Size { get; set; }
    public List<(long Lba, long Length)> Extents { get; } = new();
}

public sealed class IsoImage : IDisposable
{
    const int Sector = 2048;
    readonly Stream _s;
    public string NameSource { get; private set; } = "iso9660"; // rockridge | joliet | iso9660
    public List<IsoEntry> Files { get; } = new();

    IsoImage(Stream s) { _s = s; }

    public static IsoImage Open(string path) => Open(new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 16));

    public static IsoImage Open(Stream s)
    {
        var iso = new IsoImage(s);
        iso.Load();
        return iso;
    }

    public void Dispose() => _s.Dispose();

    byte[] Read(long lba, int len)
    {
        var b = new byte[len];
        _s.Position = lba * Sector;
        int got = 0;
        while (got < len) { int n = _s.Read(b, got, len - got); if (n <= 0) throw new InvalidDataException("ISO 파일이 잘렸습니다."); got += n; }
        return b;
    }

    static uint U32(byte[] b, int o) => BitConverter.ToUInt32(b, o);   // little-endian half of the both-endian field

    void Load()
    {
        byte[]? pvd = null, joliet = null;
        for (long lba = 16; lba < 64; lba++)
        {
            var d = Read(lba, Sector);
            if (Encoding.ASCII.GetString(d, 1, 5) != "CD001") throw new InvalidDataException("ISO 9660 이미지가 아닙니다.");
            if (d[0] == 1 && pvd == null) pvd = d;
            else if (d[0] == 2 && d[88] == 0x25 && d[89] == 0x2F && (d[90] == 0x40 || d[90] == 0x43 || d[90] == 0x45)) joliet = d;
            else if (d[0] == 255) break;
        }
        if (pvd == null) throw new InvalidDataException("ISO 9660 기본 볼륨 설명자가 없습니다.");
        // Rock Ridge: the "." record of the root directory carries the SUSP "SP" entry
        var rootRec = pvd.AsSpan(156, 34).ToArray();
        bool rr = HasRockRidge(rootRec);
        if (rr) { NameSource = "rockridge"; Walk(rootRec, "", rockRidge: true, joliet: false, 0); }
        else if (joliet != null) { NameSource = "joliet"; Walk(joliet.AsSpan(156, 34).ToArray(), "", false, true, 0); }
        else Walk(rootRec, "", false, false, 0);
    }

    bool HasRockRidge(byte[] rootRec)
    {
        var dir = Read(U32(rootRec, 2), Sector);
        int len = dir[0];
        if (len == 0) return false;
        int nameLen = dir[32];
        int su = 33 + nameLen + ((nameLen & 1) == 0 ? 1 : 0);
        return len - su >= 7 && dir[su] == (byte)'S' && dir[su + 1] == (byte)'P' && dir[su + 4] == 0xBE && dir[su + 5] == 0xEF;
    }

    void Walk(byte[] dirRec, string prefix, bool rockRidge, bool joliet, int depth)
    {
        if (depth > 32) throw new InvalidDataException("ISO 디렉터리가 너무 깊습니다.");
        long lba = U32(dirRec, 2); long size = U32(dirRec, 10);
        var data = Read(lba, (int)((size + Sector - 1) / Sector * Sector));
        int pos = 0;
        IsoEntry? multi = null;
        while (pos < size)
        {
            int len = data[pos];
            if (len == 0) { pos = (pos / Sector + 1) * Sector; continue; }
            var rec = data.AsSpan(pos, len).ToArray();
            pos += len;
            int nameLen = rec[32];
            if (nameLen == 1 && (rec[33] == 0 || rec[33] == 1)) continue; // "." and ".."
            byte flags = rec[25];
            string name;
            bool relocated = false;
            if (rockRidge)
            {
                var (nm, re) = RockRidgeName(rec, nameLen);
                relocated = re;
                name = nm ?? IsoName(rec, nameLen);
            }
            else if (joliet) name = Encoding.BigEndianUnicode.GetString(rec, 33, nameLen).Split(';')[0];
            else name = IsoName(rec, nameLen);
            if (relocated) continue; // "RE": the real place of a relocated directory is its CL link
            if (name.Contains('/') || name.Contains('\\') || name == "." || name == "..") throw new InvalidDataException("ISO에 잘못된 파일 이름이 있습니다: " + name);
            string path = prefix.Length == 0 ? name : prefix + "\\" + name;
            if ((flags & 2) != 0) { Walk(rec, path, rockRidge, joliet, depth + 1); continue; }
            long ext = U32(rec, 2), l = U32(rec, 10);
            if (multi != null && multi.Path == path) { multi.Extents.Add((ext, l)); multi.Size += l; }
            else
            {
                multi = new IsoEntry { Path = path, Size = l };
                multi.Extents.Add((ext, l));
                Files.Add(multi);
            }
            if ((flags & 0x80) == 0) multi = null;   // not continued in the next record
        }
    }

    static string IsoName(byte[] rec, int nameLen)
    {
        var n = Encoding.ASCII.GetString(rec, 33, nameLen);
        int semi = n.IndexOf(';'); if (semi >= 0) n = n[..semi];
        return n.TrimEnd('.');
    }

    /// <summary>The NM name of a directory record (following CE continuation areas), and whether it has "RE".</summary>
    (string? Name, bool Relocated) RockRidgeName(byte[] rec, int nameLen)
    {
        var sb = new StringBuilder(); bool any = false, re = false;
        int su = 33 + nameLen + ((nameLen & 1) == 0 ? 1 : 0);
        var area = rec.AsSpan(su).ToArray();
        for (int hop = 0; hop < 8 && area.Length > 0; hop++)
        {
            byte[]? next = null;
            int p = 0;
            while (p + 4 <= area.Length)
            {
                int l = area[p + 2];
                if (l < 4 || p + l > area.Length) break;
                string sig = Encoding.ASCII.GetString(area, p, 2);
                if (sig == "NM")
                {
                    byte f = area[p + 4];
                    if ((f & 6) == 0) { sb.Append(Encoding.UTF8.GetString(area, p + 5, l - 5)); any = true; }
                }
                else if (sig == "RE") re = true;
                else if (sig == "CE")
                {
                    long blk = U32(area, p + 4), off = U32(area, p + 12), cl = U32(area, p + 20);
                    var b = Read(blk, (int)((off + cl + Sector - 1) / Sector * Sector));
                    next = b.AsSpan((int)off, (int)cl).ToArray();
                }
                else if (sig == "ST") break;
                p += l;
            }
            if (next == null) break;
            area = next;
        }
        return (any ? sb.ToString() : null, re);
    }

    public IsoEntry? Find(string rel) => Files.FirstOrDefault(f => string.Equals(f.Path, rel, StringComparison.Ordinal));

    /// <summary>Copies one file out of the image.</summary>
    public void CopyTo(IsoEntry e, Stream dst, byte[] buf, Action<int>? progress = null)
    {
        foreach (var (lba, length) in e.Extents)
        {
            _s.Position = lba * Sector;
            long left = length;
            while (left > 0)
            {
                int n = _s.Read(buf, 0, (int)Math.Min(buf.Length, left));
                if (n <= 0) throw new InvalidDataException("ISO 파일이 잘렸습니다: " + e.Path);
                dst.Write(buf, 0, n);
                left -= n;
                progress?.Invoke(n);
            }
        }
    }

    public string ReadText(IsoEntry e)
    {
        using var ms = new MemoryStream();
        CopyTo(e, ms, new byte[1 << 16]);
        return Encoding.UTF8.GetString(ms.ToArray());
    }
}
