// Running Windows tools (PowerShell storage cmdlets, bcdedit, manage-bde, schtasks) with timeouts.
// Every command and its output goes to the log, unless the caller marks it secret.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;

namespace DelayOS.Setup.Platform;

public sealed record ProcResult(int Code, string Out, string Err)
{
    public bool Ok => Code == 0;
    public string All => (Out + "\n" + Err).Trim();
}

public sealed class ToolException : Exception
{
    public ToolException(string m) : base(m) { }
}

public static class Proc
{
    static readonly string Sys32 = Environment.GetFolderPath(Environment.SpecialFolder.System);
    public static string PowerShellExe => System.IO.Path.Combine(Sys32, @"WindowsPowerShell\v1.0\powershell.exe");
    public static string Tool(string name) => System.IO.Path.Combine(Sys32, name);

    [DllImport("kernel32.dll")] static extern uint GetOEMCP();
    static Encoding? _oem;
    static Encoding Oem
    {
        get
        {
            if (_oem != null) return _oem;
            Encoding.RegisterProvider(CodePagesEncodingProvider.Instance);
            try { _oem = Encoding.GetEncoding((int)GetOEMCP()); } catch { _oem = Encoding.UTF8; }
            return _oem;
        }
    }

    public static ProcResult Run(string exe, IEnumerable<string> args, int timeoutMs = 120_000, bool secret = false, bool utf8 = false, string? stdin = null)
    {
        var a = args.ToList();
        Log.Write($"실행: {System.IO.Path.GetFileName(exe)} {(secret ? "(내용 생략)" : string.Join(" ", a.Select(Quote)))}");
        var psi = new ProcessStartInfo(exe)
        {
            UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardOutput = true, RedirectStandardError = true, RedirectStandardInput = stdin != null,
            StandardOutputEncoding = utf8 ? Encoding.UTF8 : Oem, StandardErrorEncoding = utf8 ? Encoding.UTF8 : Oem,
        };
        foreach (var x in a) psi.ArgumentList.Add(x);
        using var p = Process.Start(psi) ?? throw new ToolException(exe + "을(를) 시작하지 못했습니다.");
        var so = p.StandardOutput.ReadToEndAsync();
        var se = p.StandardError.ReadToEndAsync();
        if (stdin != null) { p.StandardInput.Write(stdin); p.StandardInput.Close(); }
        if (!p.WaitForExit(timeoutMs))
        {
            try { p.Kill(true); } catch { }
            Log.Write($"시간 초과({timeoutMs / 1000}초): {System.IO.Path.GetFileName(exe)}");
            throw new ToolException($"{System.IO.Path.GetFileName(exe)}이(가) {timeoutMs / 1000}초 안에 끝나지 않았습니다.");
        }
        Task.WaitAll(new Task[] { so, se }, 10_000);
        var r = new ProcResult(p.ExitCode, so.Result, se.Result);
        if (!secret) Log.Write($"  종료 코드 {r.Code}{(r.All.Length > 0 ? "\n  " + Trunc(r.All, 4000).Replace("\n", "\n  ") : "")}");
        else Log.Write($"  종료 코드 {r.Code}");
        return r;
    }

    /// <summary>Runs a Windows PowerShell script (storage cmdlets). Stops on the first error; UTF-8 output.</summary>
    public static string Ps(string script, int timeoutMs = 300_000, bool secret = false)
    {
        string full = "$ErrorActionPreference='Stop'; $ProgressPreference='SilentlyContinue'; [Console]::OutputEncoding=[Text.Encoding]::UTF8;\n" + script;
        string enc = Convert.ToBase64String(Encoding.Unicode.GetBytes(full));
        if (!secret) Log.Write("PowerShell:\n  " + script.Trim().Replace("\n", "\n  "));
        var r = Run(PowerShellExe, new[] { "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-EncodedCommand", enc },
                    timeoutMs, secret: true, utf8: true);
        if (!secret) Log.Write("  출력: " + Trunc(r.All, 6000).Replace("\n", "\n  "));
        if (!r.Ok) throw new ToolException("PowerShell 오류: " + FirstError(r.Err.Length > 0 ? r.Err : r.Out));
        return r.Out.Trim();
    }

    /// <summary>A PowerShell single-quoted string literal.</summary>
    public static string Lit(string s) => "'" + s.Replace("'", "''") + "'";

    static string FirstError(string s)
    {
        var l = s.Split('\n').Select(x => x.Trim()).FirstOrDefault(x => x.Length > 0) ?? s;
        return Trunc(l, 400);
    }
    static string Trunc(string s, int n) => s.Length <= n ? s : s[..n] + " …";
    static string Quote(string s) => s.Contains(' ') ? "\"" + s + "\"" : s;
}
