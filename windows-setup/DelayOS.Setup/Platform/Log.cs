// Everything the app does goes to %ProgramData%\DelayOS-Setup\log.txt (append, UTF-8, timestamps).
// Secrets (BitLocker recovery keys) are never passed to Log.
using System;
using System.IO;
using System.Text;

namespace DelayOS.Setup.Platform;

public static class Log
{
    static readonly object Gate = new();
    public static string Dir { get; private set; } = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData), "DelayOS-Setup");
    public static string FilePath => Path.Combine(Dir, "log.txt");
    public static event Action<string>? Line;

    public static void UseDir(string dir) { Dir = dir; }

    public static void Write(string msg)
    {
        string line = $"{DateTime.Now:yyyy-MM-dd HH:mm:ss.fff} {msg}";
        lock (Gate)
        {
            try
            {
                Directory.CreateDirectory(Dir);
                File.AppendAllText(FilePath, line + Environment.NewLine, new UTF8Encoding(false));
            }
            catch { /* logging must never stop the app */ }
        }
        try { Line?.Invoke(msg); } catch { }
    }

    public static void Error(string what, Exception e) => Write($"오류: {what}: {e.GetType().Name}: {e.Message}\n{e.StackTrace}");
}
