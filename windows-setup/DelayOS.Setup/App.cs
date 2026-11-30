// DelayOS 설치 도우미 (DelayOS-Setup.exe): installs DelayOS next to Windows, makes a USB stick or
// downloads the ISO. docs/windows-setup.md.
//
//   DelayOS-Setup.exe                     the wizard (needs administrator rights: app.manifest)
//   DelayOS-Setup.exe --after-reboot      started by the scheduled task when Windows starts again
//   DelayOS-Setup.exe --demo              the wizard on a made-up PC; changes nothing
//   DelayOS-Setup.exe --screenshots DIR   renders every page of the demo to DIR\*.png and exits
//   --iso-url URL --sha256-url URL        other download location (also DelayOS-Setup.json)
using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Windows;
using DelayOS.Setup.Core;
using DelayOS.Setup.Platform;
using DelayOS.Setup.UI;

namespace DelayOS.Setup;

public static class AppInfo
{
    public static string Version => typeof(AppInfo).Assembly.GetCustomAttribute<AssemblyInformationalVersionAttribute>()?.InformationalVersion?.Split('+')[0] ?? "0.0.0";
    public const string Name = "DelayOS 설치 도우미";
}

public static class Program
{
    [STAThread]
    public static int Main(string[] args)
    {
        bool demo = args.Contains("--demo");
        int si = Array.IndexOf(args, "--screenshots");
        string? shots = si >= 0 && si + 1 < args.Length ? args[si + 1] : null;
        if (shots != null) demo = true;
        if (demo) Log.UseDir(Path.Combine(Path.GetTempPath(), "DelayOS-Setup-demo"));
        Log.Write($"=== {AppInfo.Name} {AppInfo.Version} 시작 ({string.Join(" ", args)}) {(demo ? "[데모]" : "")}");

        var app = new Application { ShutdownMode = ShutdownMode.OnMainWindowClose };
        app.Resources.MergedDictionaries.Add(new ResourceDictionary { Source = new Uri("pack://application:,,,/DelayOS-Setup;component/UI/Theme.xaml") });
        app.DispatcherUnhandledException += (_, e) =>
        {
            Log.Error("처리하지 못한 오류", e.Exception);
            Dlg.Info(app.MainWindow, "오류", e.Exception.Message + "\n\n기록: " + Log.FilePath);
            e.Handled = true;
        };

        SetupConfig cfg;
        try { cfg = SetupConfig.Load(AppContext.BaseDirectory, Log.Dir, args, Log.Write); }
        catch (Exception e) { Log.Error("설정", e); MessageBox.Show(e.Message, AppInfo.Name); return 2; }

        if (!demo && !Native.IsAdmin())
        {
            MessageBox.Show("관리자 권한이 필요합니다. DelayOS-Setup.exe를 마우스 오른쪽 버튼으로 눌러 '관리자 권한으로 실행'을 고르세요.", AppInfo.Name);
            return 3;
        }
        // one copy at a time: two would prepare the same disk, and the journal (state.json) of a copy that
        // is still working must not be taken for one that was interrupted (MainWindow)
        System.Threading.Mutex? single = null;
        if (!demo)
        {
            single = new System.Threading.Mutex(true, @"Global\DelayOS-Setup", out bool first);
            if (!first) { MessageBox.Show("DelayOS 설치 도우미가 이미 실행 중입니다.", AppInfo.Name); return 5; }
        }
        var w = new MainWindow(cfg, demo, args.Contains("--after-reboot"));
        if (shots != null)
        {
            try { return w.RenderScreenshots(app, shots); }
            catch (Exception e) { Log.Error("화면 저장", e); return 4; }
        }
        app.Run(w);
        GC.KeepAlive(single);
        return 0;
    }
}
