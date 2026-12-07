// 하는 일: 창 없이 VM 화면을 찍고 키·마우스를 보내는 작은 VNC 클라이언트예요 (vnc.cs).
// 부르는 곳: tools/vm/testvm.ps1, tools/vm/vm.ps1 (빌드된 tools\vnc.exe를 실행).
// Minimal headless VNC (RFB 3.8) client for testing VMs without any window.
//   vnc shot  <port> <out.png> [password]
//   vnc type  <port> <text> [password]          ("{enter}" "{tab}" "{esc}" "{super}" "{f2}" "{down}" "{up}" "{bs}" "{ctrl+alt+t}" "{wait500}")
//   vnc click <port> <x> <y> [password] [right]
//   vnc dblclick <port> <x> <y> [password]       (desktop icons: "DelayOS 설치")
//   vnc drag  <port> <x1> <y1> <x2> <y2> [password]   (press, move, release: sliders, the partition bar of the installer)
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Threading;

class Vnc
{
    static NetworkStream s;
    static int W, H;

    static byte[] Read(int n) { var b = new byte[n]; int o = 0; while (o < n) { int r = s.Read(b, o, n - o); if (r <= 0) throw new IOException("closed"); o += r; } return b; }
    static uint U32(byte[] b, int o) { return (uint)(b[o] << 24 | b[o + 1] << 16 | b[o + 2] << 8 | b[o + 3]); }
    static int U16(byte[] b, int o) { return b[o] << 8 | b[o + 1]; }
    static void Send(params byte[] b) { s.Write(b, 0, b.Length); }

    static byte Rev(byte x) { byte r = 0; for (int i = 0; i < 8; i++) if ((x & (1 << i)) != 0) r |= (byte)(1 << (7 - i)); return r; }

    static void Connect(int port, string pass)
    {
        var c = new TcpClient("127.0.0.1", port); c.NoDelay = true; s = c.GetStream();
        Read(12); Send(Encoding.ASCII.GetBytes("RFB 003.008\n"));
        int n = Read(1)[0];
        if (n == 0) { var l = U32(Read(4), 0); throw new Exception(Encoding.ASCII.GetString(Read((int)l))); }
        var types = Read(n);
        bool hasNone = Array.IndexOf(types, (byte)1) >= 0;
        if (hasNone && string.IsNullOrEmpty(pass)) { Send(1); }
        else
        {
            Send(2);
            var ch = Read(16);
            var key = new byte[8]; var pb = Encoding.ASCII.GetBytes(pass ?? "");
            for (int i = 0; i < 8; i++) key[i] = Rev(i < pb.Length ? pb[i] : (byte)0);
            var des = new DESCryptoServiceProvider { Mode = CipherMode.ECB, Padding = PaddingMode.None };
            ICryptoTransform t;
            try { t = des.CreateEncryptor(key, null); }
            catch (CryptographicException) { // weak key: use the raw DES via reflection-free fallback
                var m = typeof(DESCryptoServiceProvider).GetMethod("_NewEncryptor", System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Instance);
                t = (ICryptoTransform)m.Invoke(des, new object[] { key, CipherMode.ECB, null, 0, 0 });
            }
            Send(t.TransformFinalBlock(ch, 0, 16));
        }
        if (U32(Read(4), 0) != 0) throw new Exception("auth failed");
        Send(1); // shared
        var si = Read(24); W = U16(si, 0); H = U16(si, 2);
        Read((int)U32(si, 20));
        // 32bpp little-endian BGRX
        Send(0, 0, 0, 0, 32, 24, 0, 1, 0, 255, 0, 255, 0, 255, 16, 8, 0, 0, 0, 0);
        Send(2, 0, 0, 1, 0, 0, 0, 0); // raw only
    }

    static void Shot(string file)
    {
        var bmp = new Bitmap(W, H, PixelFormat.Format32bppRgb);
        Send(3, 0, 0, 0, 0, 0, (byte)(W >> 8), (byte)W, (byte)(H >> 8), (byte)H);
        var bd = bmp.LockBits(new Rectangle(0, 0, W, H), ImageLockMode.WriteOnly, PixelFormat.Format32bppRgb);
        bool got = false;
        while (!got)
        {
            int type = Read(1)[0];
            if (type == 0)
            {
                var h = Read(3); int nr = U16(h, 1);
                for (int i = 0; i < nr; i++)
                {
                    var r = Read(12); int x = U16(r, 0), y = U16(r, 2), w = U16(r, 4), hh = U16(r, 6); int enc = (int)U32(r, 8);
                    if (enc == 0)
                    {
                        var px = Read(w * hh * 4);
                        for (int row = 0; row < hh; row++)
                            if (y + row < H) Marshal.Copy(px, row * w * 4, bd.Scan0 + ((y + row) * bd.Stride + x * 4), Math.Min(w, W - x) * 4);
                    }
                    else if (enc == -223) { W = w; H = hh; } // desktop size
                    else throw new Exception("unexpected encoding " + enc);
                }
                got = true;
            }
            else if (type == 1) { var h = Read(5); int nc = U16(h, 3); Read(nc * 6); }
            else if (type == 2) { }
            else if (type == 3) { var h = Read(7); Read((int)U32(h, 3)); }
            else throw new Exception("unknown msg " + type);
        }
        bmp.UnlockBits(bd);
        bmp.Save(file, ImageFormat.Png);
    }

    static void Key(uint ks, bool down) { Send(4, (byte)(down ? 1 : 0), 0, 0, (byte)(ks >> 24), (byte)(ks >> 16), (byte)(ks >> 8), (byte)ks); }
    static void Tap(params uint[] keys) { foreach (var k in keys) Key(k, true); Thread.Sleep(30); for (int i = keys.Length - 1; i >= 0; i--) Key(keys[i], false); Thread.Sleep(30); }

    static readonly Dictionary<string, uint> Named = new Dictionary<string, uint> {
        {"enter",0xff0d},{"tab",0xff09},{"esc",0xff1b},{"bs",0xff08},{"del",0xffff},{"up",0xff52},{"down",0xff54},{"left",0xff51},{"right",0xff53},
        {"home",0xff50},{"end",0xff57},{"pgup",0xff55},{"pgdn",0xff56},{"space",0x20},{"super",0xffeb},{"ctrl",0xffe3},{"alt",0xffe9},{"shift",0xffe1},
        {"ralt",0xffea},{"hangul",0xff31},{"hanja",0xff34},
        {"f1",0xffbe},{"f2",0xffbf},{"f3",0xffc0},{"f4",0xffc1},{"f5",0xffc2},{"f6",0xffc3},{"f7",0xffc4},{"f8",0xffc5},{"f9",0xffc6},{"f10",0xffc7},{"f11",0xffc8},{"f12",0xffc9},
    };

    static void Type(string text)
    {
        for (int i = 0; i < text.Length; i++)
        {
            if (text[i] == '{')
            {
                int e = text.IndexOf('}', i); var tok = text.Substring(i + 1, e - i - 1).ToLowerInvariant(); i = e;
                if (tok.StartsWith("wait")) { Thread.Sleep(int.Parse(tok.Substring(4))); continue; }
                var parts = tok.Split('+'); var ks = new List<uint>();
                foreach (var p in parts) ks.Add(Named.ContainsKey(p) ? Named[p] : (uint)p[0]);
                Tap(ks.ToArray()); continue;
            }
            char ch = text[i];
            bool shift = "~!@#$%^&*()_+{}|:\"<>?ABCDEFGHIJKLMNOPQRSTUVWXYZ".IndexOf(ch) >= 0;
            if (shift) Tap(0xffe1, ch); else Tap(ch);
        }
    }

    static int Main(string[] a)
    {
        try
        {
            int port = int.Parse(a[1]);
            if (a[0] == "shot") { Connect(port, a.Length > 3 ? a[3] : null); Shot(a[2]); }
            else if (a[0] == "type") { Connect(port, a.Length > 3 ? a[3] : null); Type(a[2]); Thread.Sleep(200); }
            else if (a[0] == "click")
            {
                Connect(port, a.Length > 4 ? a[4] : null);
                int x = int.Parse(a[2]), y = int.Parse(a[3]); byte btn = (byte)(a.Length > 5 && a[5] == "right" ? 4 : 1);
                Send(5, 0, (byte)(x >> 8), (byte)x, (byte)(y >> 8), (byte)y); Thread.Sleep(80);
                Send(5, btn, (byte)(x >> 8), (byte)x, (byte)(y >> 8), (byte)y); Thread.Sleep(80);
                Send(5, 0, (byte)(x >> 8), (byte)x, (byte)(y >> 8), (byte)y); Thread.Sleep(200);
            }
            else if (a[0] == "move")
            {
                // vnc.exe move <port> <x> <y> [password]: only move the pointer (hover: link, window edge, cursor tests)
                Connect(port, a.Length > 4 ? a[4] : null);
                int x = int.Parse(a[2]), y = int.Parse(a[3]);
                Send(5, 0, (byte)(x >> 8), (byte)x, (byte)(y >> 8), (byte)y); Thread.Sleep(300);
            }
            else if (a[0] == "dblclick")
            {
                // two clicks on one connection, 100 ms apart: two "vnc click" calls are too slow for a double-click
                Connect(port, a.Length > 4 ? a[4] : null);
                int x = int.Parse(a[2]), y = int.Parse(a[3]);
                Send(5, 0, (byte)(x >> 8), (byte)x, (byte)(y >> 8), (byte)y); Thread.Sleep(80);
                for (int i = 0; i < 2; i++)
                {
                    Send(5, 1, (byte)(x >> 8), (byte)x, (byte)(y >> 8), (byte)y); Thread.Sleep(40);
                    Send(5, 0, (byte)(x >> 8), (byte)x, (byte)(y >> 8), (byte)y); Thread.Sleep(100);
                }
                Thread.Sleep(200);
            }
            else if (a[0] == "drag")
            {
                // vnc.exe drag <port> <x1> <y1> <x2> <y2> [password]: press at (x1,y1), move in steps, release at (x2,y2)
                Connect(port, a.Length > 6 ? a[6] : null);
                int x1 = int.Parse(a[2]), y1 = int.Parse(a[3]), x2 = int.Parse(a[4]), y2 = int.Parse(a[5]);
                Send(5, 0, (byte)(x1 >> 8), (byte)x1, (byte)(y1 >> 8), (byte)y1); Thread.Sleep(100);
                Send(5, 1, (byte)(x1 >> 8), (byte)x1, (byte)(y1 >> 8), (byte)y1); Thread.Sleep(150);
                for (int s = 1; s <= 20; s++) { int x = x1 + (x2 - x1) * s / 20, y = y1 + (y2 - y1) * s / 20; Send(5, 1, (byte)(x >> 8), (byte)x, (byte)(y >> 8), (byte)y); Thread.Sleep(30); }
                Send(5, 0, (byte)(x2 >> 8), (byte)x2, (byte)(y2 >> 8), (byte)y2); Thread.Sleep(200);
            }
            return 0;
        }
        catch (Exception e) { Console.Error.WriteLine(e.Message); return 1; }
    }
}
