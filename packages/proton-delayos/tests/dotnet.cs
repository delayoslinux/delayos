// Proton smoke test: a .NET Framework console program (runs on Proton's wine-mono).
//   dotnet.exe           prints "OK dotnet <runtime> <sum> <linq> <sha> <sqrt2>" when the class library pieces it
//                        touches work
//   dotnet.exe bench N   N rounds of string building, a dictionary, LINQ and SHA-256 over 256 KiB:
//                        "bench dotnet N <milliseconds>"
using System;
using System.Linq;
using System.Text;
using System.Diagnostics;
using System.Collections.Generic;
using System.Security.Cryptography;
class P {
  static int Main(string[] args) {
    if (args.Length >= 2 && args[0] == "bench") return Bench(int.Parse(args[1]));
    long sum = 0; for (int i = 1; i <= 100000; i++) sum += i % 7 * i;
    var words = new List<string> { "delta", "alpha", "charlie", "bravo" };
    string linq = string.Join(",", words.OrderBy(w => w).Select(w => w.Substring(0, 1).ToUpper()));
    string sha;
    using (var h = SHA256.Create()) sha = BitConverter.ToString(h.ComputeHash(Encoding.UTF8.GetBytes("delayos"))).Replace("-", "").Substring(0, 12).ToLower();
    var sb = new StringBuilder(); sb.AppendFormat("{0:F2}", Math.Sqrt(2));
    Console.WriteLine("OK dotnet {0} {1} {2} {3} {4}", Environment.Version.Major, sum, linq, sha, sb);
    return 0;
  }

  static int Bench(int n) {
    var data = new byte[256 * 1024]; for (int i = 0; i < data.Length; i++) data[i] = (byte)(i * 31);
    var sw = Stopwatch.StartNew(); long acc = 0;
    using (var h = SHA256.Create())
      for (int r = 0; r < n; r++) {
        var sb = new StringBuilder();
        for (int i = 0; i < 2000; i++) sb.Append(i).Append(',');
        var d = new Dictionary<string, int>();
        foreach (var s in sb.ToString().Split(',')) if (s.Length > 0) d[s] = s.Length;
        acc += d.Values.Where(v => v > 2).Sum() + h.ComputeHash(data)[r % 32];
      }
    sw.Stop();
    Console.WriteLine("bench dotnet {0} {1:F1}", n, sw.Elapsed.TotalMilliseconds + (acc < 0 ? 1 : 0));
    return 0;
  }
}
