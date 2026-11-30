// The wizard. Pages are built in code from Ui.* helpers; the flow depends on the first choice:
//   설치:      시작 → 설치 방식 → 설치 위치 → ISO 파일 → 확인 → 준비 → 다시 시작
//   USB 만들기: 시작 → ISO 파일 → USB 선택 → USB 쓰기 → 완료
//   ISO만:     시작 → ISO 파일 → 내려받기 → 완료
//   (--after-reboot) Windows started again while the installation was pending: 설치 확인
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Effects;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using DelayOS.Setup.Core;
using DelayOS.Setup.Platform;

namespace DelayOS.Setup.UI;

public sealed class WizardState
{
    public StartChoice Choice = StartChoice.Install;
    public InstallMode Mode = InstallMode.Full;
    public TargetKind Target = TargetKind.BesideWindows;
    public long DelayBytes;
    public int? OtherDisk;
    public bool UseLocalIso;
    public string LocalIso = "";
    public bool UnverifiedOk;
    public string IsoFolder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Downloads");
    public DiskInfo? Usb;
    public bool SuspendBitLocker = true;
    public bool KeyAck;
    public bool DisableFastStartup = true;
    public bool BackupAck;
    public string IsoPath = "";
    public string IsoSha = "";
    public string Error = "";
}

sealed class PageDef
{
    public string Key = "", Step = "";
    public Func<FrameworkElement> Build = () => new Grid();
    public Func<bool> CanNext = () => true;
    public Func<Task<bool>>? OnNext;
    public string NextText = "다음";
    public bool NoBack, NoNext;
}

public sealed class MainWindow : Window
{
    readonly SetupConfig _cfg;
    readonly bool _demo, _afterReboot;
    SystemFacts? _facts;
    string? _probeError;
    readonly WizardState W = new();
    Journal? _pending;
    List<PageDef> _flow = new();
    int _idx;
    CancellationTokenSource? _cts;
    bool _busy;

    readonly Border _root;
    readonly StackPanel _stepper = new() { Margin = new Thickness(0, 28, 0, 0) };
    readonly ContentControl _host = new();
    readonly Button _back, _next;
    readonly ScrollViewer _scroll;

    // work page widgets
    ProgressBar? _bar;
    TextBlock? _status, _detail;
    StackPanel? _logLines;

    public MainWindow(SetupConfig cfg, bool demo, bool afterReboot)
    {
        _cfg = cfg; _demo = demo; _afterReboot = afterReboot;
        Title = AppInfo.Name + (demo ? " (데모)" : "");
        Width = 980; Height = 680; WindowStyle = WindowStyle.None; AllowsTransparency = true; Background = Brushes.Transparent;
        ResizeMode = ResizeMode.CanMinimize; WindowStartupLocation = WindowStartupLocation.CenterScreen;
        FontFamily = (FontFamily)Application.Current.Resources["UiFont"];
        // window icon: the exe icon (ApplicationIcon); the logo itself is drawn as vectors (Ui.Logo)

        // ---- sidebar
        var side = new StackPanel { Margin = new Thickness(28, 26, 18, 20) };
        var brand = new StackPanel { Orientation = Orientation.Horizontal };
        brand.Children.Add(Ui.Logo(34, new Thickness(0, 0, 10, 0)));
        var bt = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
        bt.Children.Add(Ui.T("DelayOS", 16, "Text1", FontWeights.Bold));
        bt.Children.Add(Ui.T("설치 도우미", 12, "Text2"));
        brand.Children.Add(bt);
        side.Children.Add(brand);
        side.Children.Add(_stepper);
        var sideBorder = new Border
        {
            Child = new DockPanel { Children = { side } }, Background = new SolidColorBrush(Color.FromArgb(0x26, 0x00, 0x00, 0x00)),
            CornerRadius = new CornerRadius(22, 0, 0, 22), BorderBrush = Ui.B("Rim"), BorderThickness = new Thickness(0, 0, 1, 0),
        };
        var ver = Ui.T($"버전 {AppInfo.Version}{(demo ? " · 데모" : "")}", 11, "Text3", null, new Thickness(28, 0, 0, 18));
        ver.VerticalAlignment = VerticalAlignment.Bottom;

        // ---- caption buttons
        var caption = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0, 10, 12, 0) };
        caption.Children.Add(Ui.Btn("\uE921", "Caption", (_, _) => WindowState = WindowState.Minimized));
        caption.Children.Add(Ui.Btn("\uE8BB", "Caption", (_, _) => Close()));

        // ---- content + footer
        _scroll = new ScrollViewer { VerticalScrollBarVisibility = ScrollBarVisibility.Auto, Content = _host, Padding = new Thickness(0, 0, 14, 0) };
        _back = Ui.Btn("뒤로", "Ghost", (_, _) => Go(-1), new Thickness(0, 0, 10, 0));
        _next = Ui.Btn("다음", "Primary", async (_, _) => await NextAsync());
        var footer = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right, Children = { _back, _next } };
        var main = new Grid { Margin = new Thickness(36, 8, 22, 24) };
        main.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
        main.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        main.Children.Add(_scroll);
        Grid.SetRow(footer, 1); footer.Margin = new Thickness(0, 14, 14, 0);
        main.Children.Add(footer);

        var grid = new Grid();
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(250) });
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        grid.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
        Grid.SetRowSpan(sideBorder, 2); grid.Children.Add(sideBorder);
        Grid.SetRowSpan(ver, 2); grid.Children.Add(ver);
        Grid.SetColumn(caption, 1); grid.Children.Add(caption);
        Grid.SetColumn(main, 1); Grid.SetRow(main, 1); grid.Children.Add(main);

        _root = new Border
        {
            CornerRadius = new CornerRadius(22), Background = Ui.WindowBackground(), BorderBrush = new SolidColorBrush(Color.FromArgb(0x33, 0xFF, 0xFF, 0xFF)),
            BorderThickness = new Thickness(1), Child = grid, Margin = new Thickness(14),
            Effect = new DropShadowEffect { BlurRadius = 28, ShadowDepth = 0, Opacity = 0.55 },
        };
        Content = _root;
        MouseLeftButtonDown += (_, e) => { if (e.ButtonState == MouseButtonState.Pressed && e.OriginalSource is Border or Grid or StackPanel) try { DragMove(); } catch { } };
        Closing += (_, e) =>
        {
            // The window stays until the work has stopped and its undo has run: both are on background
            // threads, and closing the main window ends the process, so "닫으면 되돌립니다" used to kill
            // the undo it promised (C: shrunk, DELAYSETUP and the boot entry left behind).
            if (!_busy) return;
            e.Cancel = true;
            if (_closing) return;
            if (!Dlg.Ask(this, "그만할까요?", "작업 중입니다. 지금 닫으면 지금까지 한 일을 되돌립니다(내려받은 부분은 남아 다음에 이어받습니다). 진행 중인 단계가 끝나야 되돌릴 수 있어 창이 닫히기까지 시간이 걸릴 수 있습니다.", "닫기", "계속하기", danger: true)) return;
            if (!_busy) { Close(); return; }       // it ended while the question was open
            _closing = true;
            if (_status != null) _status.Text = "멈추는 중… 진행 중인 단계가 끝나면 되돌리고 닫습니다";
            _cts?.Cancel();
        };

        if (!_demo) _pending = Journal.Load();
        // Still "preparing" although no other copy of the app runs (Program.Main holds a mutex): the app
        // was closed in Task Manager, crashed, or the PC lost power in the middle of the preparation, so
        // its rollback never ran. That journal used to be ignored (fresh wizard) and then overwritten by
        // the next attempt: the shrunk C:, DELAYSETUP and boot entry stayed for good.
        if (_pending is { Status: "preparing", Plan: not null } && _pending.Done.Count > 0)
        {
            _pending.Status = "failed";
            _pending.LastError = "준비가 중간에 끊겼습니다 (앱이 닫혔거나 PC가 꺼졌습니다). '모두 되돌리기'로 원래대로 돌려 놓으세요.";
            try { _pending.Save(); } catch (Exception e) { Log.Error("state.json", e); }
            Log.Write("중간에 끊긴 준비를 찾았습니다: " + string.Join(", ", _pending.Done));
        }
        bool resume = _pending != null && (_pending.Status == "ready" || _pending.Status == "failed") && _pending.Plan != null;
        SetFlow(resume || _afterReboot && _pending != null ? AfterRebootFlow() : InstallFlow());
        Loaded += async (_, _) => await LoadFactsAsync();
    }


    async Task LoadFactsAsync()
    {
        try { _facts = _demo ? MockSystem.Facts() : await Task.Run(Probe.Read); }
        catch (Exception e) { Log.Error("PC 정보", e); _probeError = e.Message; }
        Render();
    }

    // ================================================================================== flow
    void SetFlow(List<PageDef> f) { _flow = f; _idx = 0; Render(); }

    List<PageDef> InstallFlow() => W.Choice switch
    {
        StartChoice.Usb => new() { Welcome(), Iso(), UsbPick(), Work("USB 쓰기"), Done() },
        StartChoice.IsoOnly => new() { Welcome(), Iso(), Work("내려받기"), Done() },
        StartChoice.Uninstall => new() { Welcome(), Uninstall() },
        _ => new() { Welcome(), ModePage(), Where(), Iso(), Confirm(), Work("준비"), Finish() },
    };

    List<PageDef> AfterRebootFlow() => new() { AfterReboot() };

    void Go(int d)
    {
        if (_busy) return;
        _idx = Math.Clamp(_idx + d, 0, _flow.Count - 1);
        Render();
    }

    async Task NextAsync()
    {
        var p = _flow[_idx];
        if (!p.CanNext()) return;
        if (p.OnNext != null)
        {
            _next.IsEnabled = false;
            bool ok;
            try { ok = await p.OnNext(); }
            catch (Exception e) { Log.Error(p.Key, e); Dlg.Info(this, "진행할 수 없습니다", e.Message); ok = false; }
            if (!ok) { UpdateNav(); return; }
        }
        if (_idx < _flow.Count - 1) { _idx++; Render(); }
    }

    public void Render()
    {
        var p = _flow[_idx];
        _stepper.Children.Clear();
        var steps = _flow.Select(x => x.Step).Distinct().ToList();
        int cur = steps.IndexOf(p.Step);
        for (int i = 0; i < steps.Count; i++) _stepper.Children.Add(StepItem(i + 1, steps[i], i < cur ? 0 : i == cur ? 1 : 2));
        _host.Content = p.Build();
        _scroll.ScrollToTop();
        UpdateNav();
    }

    void UpdateNav()
    {
        var p = _flow[_idx];
        _back.Visibility = p.NoBack || _idx == 0 ? Visibility.Collapsed : Visibility.Visible;
        _next.Visibility = p.NoNext ? Visibility.Collapsed : Visibility.Visible;
        _next.Content = p.NextText;
        _next.IsEnabled = !_busy && p.CanNext();
        _back.IsEnabled = !_busy;
    }

    static UIElement StepItem(int n, string text, int state)
    {
        var g = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 0, 0, 14) };
        var circle = new Border
        {
            Width = 26, Height = 26, CornerRadius = new CornerRadius(13), Margin = new Thickness(0, 0, 12, 0),
            Background = state == 1 ? Ui.B("Accent") : state == 0 ? Ui.B("AccentSoft") : Brushes.Transparent,
            BorderBrush = state == 2 ? Ui.B("Rim") : Ui.B("Accent"), BorderThickness = new Thickness(1.5),
            Child = new TextBlock
            {
                Text = state == 0 ? "\uE73E" : n.ToString(), FontFamily = state == 0 ? new FontFamily("Segoe MDL2 Assets") : (FontFamily)Application.Current.Resources["UiFont"],
                FontSize = state == 0 ? 11 : 12.5, FontWeight = FontWeights.SemiBold, Foreground = state == 2 ? Ui.B("Text3") : Brushes.White,
                HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center,
            },
        };
        g.Children.Add(circle);
        var t = Ui.T(text, 14, state == 2 ? "Text3" : "Text1", state == 1 ? FontWeights.SemiBold : FontWeights.Normal);
        t.VerticalAlignment = VerticalAlignment.Center;
        g.Children.Add(t);
        return g;
    }

    StackPanel Page(string title, string sub)
    {
        var sp = new StackPanel { Margin = new Thickness(0, 6, 0, 0) };
        sp.Children.Add(Ui.H(title));
        sp.Children.Add(Ui.Sub(sub));
        return sp;
    }

    // ================================================================================== pages
    PageDef Welcome() => new()
    {
        Key = "welcome", Step = "시작",
        CanNext = () => _facts != null && (W.Choice != StartChoice.Install || Planner.PcProblem(_facts) == null),
        OnNext = () => { var keep = W.Choice; _flow = InstallFlow(); _idx = 0; return Task.FromResult(true); },
        Build = () =>
        {
            var sp = Page("DelayOS를 이 PC에 설치합니다", "게임에 맞춘 Arch Linux + KDE Plasma 6 배포판입니다. Windows는 그대로 두고 옆에 설치할 수 있습니다.");
            if (_facts == null && _probeError == null)
                sp.Children.Add(Ui.Note("info", "PC 정보를 확인하는 중…", text: "디스크, 부팅 방식, BitLocker 상태를 읽고 있습니다."));
            if (_probeError != null) sp.Children.Add(Ui.Note("danger", "PC 정보를 읽지 못했습니다", text: _probeError + "\n기록: " + Log.FilePath));
            string? pcProblem = _facts == null ? null : Planner.PcProblem(_facts);
            var install = Ui.Card("start", "\uE7F4", "이 PC에 DelayOS 설치", "Windows 옆이나 다른 드라이브에 설치합니다. 몇 번 누르면 나머지는 다시 시작한 뒤 저절로 진행됩니다.",
                                  W.Choice == StartChoice.Install, () => { W.Choice = StartChoice.Install; UpdateNav(); }, "추천");
            if (pcProblem != null) { install.IsEnabled = false; if (W.Choice == StartChoice.Install) W.Choice = StartChoice.Usb; }
            sp.Children.Add(install);
            if (pcProblem != null) sp.Children.Add(Ui.Note("warn", "이 PC에는 바로 설치할 수 없습니다", text: pcProblem));
            sp.Children.Add(Ui.Card("start", "\uE88E", "USB 설치 디스크 만들기", "DelayOS ISO를 USB 메모리에 씁니다. 다른 PC에 설치하거나 직접 설치할 때 씁니다.",
                                    W.Choice == StartChoice.Usb, () => { W.Choice = StartChoice.Usb; UpdateNav(); }));
            sp.Children.Add(Ui.Card("start", "\uE896", "ISO 파일만 내려받기", "공식 ISO를 내려받고 sha256을 확인해 폴더에 저장합니다.",
                                    W.Choice == StartChoice.IsoOnly, () => { W.Choice = StartChoice.IsoOnly; UpdateNav(); }));
            var un = Ui.Btn("DelayOS를 지우고 공간을 Windows로 되돌리려면", "Link", (_, _) => { W.Choice = StartChoice.Uninstall; _flow = InstallFlow(); _idx = 1; Render(); });
            un.Margin = new Thickness(4, 6, 0, 0);
            sp.Children.Add(un);
            return sp;
        },
    };

    PageDef ModePage() => new()
    {
        Key = "mode", Step = "설치 방식",
        Build = () =>
        {
            var sp = Page("무엇을 설치할까요?", "설치한 뒤에도 앱은 언제든지 더하거나 뺄 수 있습니다.");
            sp.Children.Add(Ui.Card("mode", "\uE7FC", "추천 (전체)", "웹 브라우저, VLC, Windows 게임 지원(Wine, Proton, Lutris, Bottles), Android 앱, LibreOffice, GIMP 등을 함께 설치합니다.",
                                    W.Mode == InstallMode.Full, () => { W.Mode = InstallMode.Full; W.DelayBytes = 0; }, "기본"));
            sp.Children.Add(Ui.Card("mode", "\uE8A9", "최소", "꼭 필요한 것만: 데스크톱, 파일 탐색기, 설정, Store, 터미널, 계산기, 메모장, 한글 입력, 드라이버, 게이밍 모드. 나머지는 Store에서 설치합니다.",
                                    W.Mode == InstallMode.Minimal, () => { W.Mode = InstallMode.Minimal; W.DelayBytes = 0; }));
            sp.Children.Add(Ui.T("설치 USB의 설치 프로그램에서 고르는 것과 같은 결과입니다. 최소로 설치해도 Store의 '추천 구성 다시 설치'로 전체 구성이 됩니다(인터넷 필요).", 12.5, "Text3", null, new Thickness(4, 4, 0, 0)));
            return sp;
        },
    };

    long PlanIsoSize() => W.UseLocalIso && File.Exists(W.LocalIso) ? new FileInfo(W.LocalIso).Length : Planner.EstimatedIso;

    /// <summary>Facts for planning: a downloaded ISO will take its size from C: first.</summary>
    SystemFacts PlanFacts()
    {
        var f = _facts!;
        if (W.UseLocalIso || f.C == null) return f;
        var c = f.C;
        var copy = new SystemFacts
        {
            IsAdmin = f.IsAdmin, IsUefi = f.IsUefi, Is64Bit = f.Is64Bit, SecureBoot = f.SecureBoot, BitLockerOn = f.BitLockerOn, FastStartup = f.FastStartup,
            RamBytes = f.RamBytes, EspFree = f.EspFree, EspSize = f.EspSize, Disks = f.Disks, BitLockerText = f.BitLockerText, WindowsVersion = f.WindowsVersion,
            C = new WindowsVolume
            {
                DiskNumber = c.DiskNumber, PartitionNumber = c.PartitionNumber, Offset = c.Offset, PartSize = c.PartSize, SupportedMin = c.SupportedMin,
                SupportedMax = c.SupportedMax, FileSystem = c.FileSystem, FsFree = Math.Max(0, c.FsFree - Planner.EstimatedIso),
                IsoReserve = Math.Min(c.FsFree, Planner.EstimatedIso),
            },
        };
        return copy;
    }

    PageDef Where() => new()
    {
        Key = "where", Step = "설치 위치",
        CanNext = () =>
        {
            if (_facts == null) return false;
            if (W.Target == TargetKind.BesideWindows) return Planner.BesideWindows(PlanFacts(), W.Mode, PlanIsoSize()).Possible;
            return W.OtherDisk != null && Planner.OtherDisks(_facts, W.Mode, PlanIsoSize()).Any(c => c.Eligible && c.Disk.Number == W.OtherDisk);
        },
        Build = () =>
        {
            var sp = Page("어디에 설치할까요?", "기존 파티션은 지우지 않습니다. Windows 옆에 설치할 때는 C: 드라이브의 빈 공간 일부만 떼어 씁니다.");
            var lim = Planner.BesideWindows(PlanFacts(), W.Mode, PlanIsoSize());
            var detail = new StackPanel();
            sp.Children.Add(Ui.Card("where", "\uE7F8", "Windows 옆에", "C: 드라이브를 줄여 생긴 공간에 설치합니다. PC를 켤 때 DelayOS와 Windows 중에서 고를 수 있습니다.",
                                    W.Target == TargetKind.BesideWindows, () => { W.Target = TargetKind.BesideWindows; Fill(); UpdateNav(); }, "추천"));
            sp.Children.Add(Ui.Card("where", "\uEDA2", "다른 드라이브", "Windows가 없는 다른 디스크의 빈 공간에 설치합니다.",
                                    W.Target == TargetKind.OtherDisk, () => { W.Target = TargetKind.OtherDisk; Fill(); UpdateNav(); }));
            sp.Children.Add(detail);
            Fill();
            return sp;

            void Fill()
            {
                detail.Children.Clear();
                detail.Margin = new Thickness(0, 8, 0, 0);
                if (W.Target == TargetKind.BesideWindows) detail.Children.Add(BesideDetail(lim));
                else detail.Children.Add(OtherDetail());
            }
        },
    };

    UIElement BesideDetail(SizeLimits lim)
    {
        var sp = new StackPanel();
        if (!lim.Possible) { sp.Children.Add(Ui.Note("warn", "Windows 옆에 설치할 수 없습니다", text: lim.Reason)); return sp; }
        var c = _facts!.C!;
        if (W.DelayBytes < lim.Min || W.DelayBytes > lim.Max) W.DelayBytes = lim.Default;
        var head = new Grid();
        head.Children.Add(Ui.T("DelayOS에 줄 공간", 14, "Text1", FontWeights.SemiBold));
        var val = Ui.T("", 22, "Text1", FontWeights.Bold);
        val.HorizontalAlignment = HorizontalAlignment.Right;
        head.Children.Add(val);
        var slider = new Slider
        {
            Minimum = lim.Min / (double)Units.GiB, Maximum = lim.Max / (double)Units.GiB, Value = W.DelayBytes / (double)Units.GiB,
            IsSnapToTickEnabled = true, TickFrequency = 1, SmallChange = 1, LargeChange = 10, Margin = new Thickness(0, 8, 0, 2),
        };
        var ends = new Grid();
        ends.Children.Add(Ui.T($"최소 {Units.Gb(lim.Min)}", 12, "Text3"));
        var mx = Ui.T($"최대 {Units.Gb(lim.Max)}", 12, "Text3"); mx.HorizontalAlignment = HorizontalAlignment.Right; ends.Children.Add(mx);
        var bar = new Grid { Height = 30, Margin = new Thickness(0, 16, 0, 8) };
        var legend = new WrapPanel();
        var after = Ui.T("", 13, "Text2", null, new Thickness(0, 6, 0, 0));
        void Upd()
        {
            W.DelayBytes = (long)Math.Round(slider.Value) * Units.GiB;
            val.Text = Units.Gb(W.DelayBytes);
            long used = c.Used, winFree = c.FsFree - W.DelayBytes - lim.Staging, total = c.PartSize;
            bar.ColumnDefinitions.Clear(); bar.Children.Clear();
            void Seg(long size, string color, int col, CornerRadius cr)
            {
                bar.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(Math.Max(size, total / 200), GridUnitType.Star) });
                var b = new Border { Background = new SolidColorBrush((Color)ColorConverter.ConvertFromString(color)), CornerRadius = cr, Margin = new Thickness(0, 0, 2, 0) };
                Grid.SetColumn(b, col); bar.Children.Add(b);
            }
            Seg(used, "#5B6785", 0, new CornerRadius(8, 0, 0, 8));
            Seg(Math.Max(0, winFree), "#2E3A5C", 1, new CornerRadius(0));
            Seg(W.DelayBytes, "#4D6BFE", 2, new CornerRadius(0));
            Seg(lim.Staging, "#FFB547", 3, new CornerRadius(0, 8, 8, 0));
            legend.Children.Clear();
            legend.Children.Add(Legend("#5B6785", $"Windows 사용 중 {Units.Gb(used)}"));
            legend.Children.Add(Legend("#2E3A5C", $"Windows 빈 공간 {Units.Gb(Math.Max(0, winFree))}"));
            legend.Children.Add(Legend("#4D6BFE", $"DelayOS {Units.Gb(W.DelayBytes)}"));
            legend.Children.Add(Legend("#FFB547", $"설치 파일 {Units.Gb(lim.Staging)} (설치 후 DelayOS에 합침)"));
            after.Text = $"C: 드라이브: {Units.Gb(c.PartSize)} → {Units.Gb(c.PartSize - W.DelayBytes - lim.Staging)}. Windows에는 빈 공간이 최소 {Units.Gb(lim.WinReserve)} 남도록 했습니다.";
        }
        slider.ValueChanged += (_, _) => Upd();
        Upd();
        sp.Children.Add(head); sp.Children.Add(slider); sp.Children.Add(ends); sp.Children.Add(bar); sp.Children.Add(legend); sp.Children.Add(after);
        var defBtn = Ui.Btn($"권장 크기로 ({Units.Gb(lim.Default)})", "Link", (_, _) => slider.Value = lim.Default / (double)Units.GiB);
        defBtn.Margin = new Thickness(0, 8, 0, 0); defBtn.HorizontalAlignment = HorizontalAlignment.Left;
        sp.Children.Add(defBtn);
        return Ui.Glass(sp, new Thickness(20, 16, 20, 16));
    }

    static UIElement Legend(string color, string text)
    {
        var sp = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 4, 18, 0) };
        sp.Children.Add(new Border { Width = 10, Height = 10, CornerRadius = new CornerRadius(3), Background = new SolidColorBrush((Color)ColorConverter.ConvertFromString(color)), Margin = new Thickness(0, 0, 6, 0), VerticalAlignment = VerticalAlignment.Center });
        sp.Children.Add(Ui.T(text, 12, "Text2"));
        return sp;
    }

    UIElement OtherDetail()
    {
        var sp = new StackPanel();
        var list = Planner.OtherDisks(_facts!, W.Mode, PlanIsoSize());
        if (W.OtherDisk != null && !list.Any(c => c.Eligible && c.Disk.Number == W.OtherDisk)) W.OtherDisk = null;
        foreach (var ch in list)
        {
            var card = Ui.Card("disk", ch.Disk.IsUsbLike ? "\uE88E" : "\uEDA2", ch.Disk.Title,
                               ch.Eligible ? $"{ch.Reason}. DelayOS {Units.Gb(ch.DelayBytes)}" + (ch.Disk.IsRaw ? " · GPT로 초기화합니다" : "") : ch.Reason,
                               W.OtherDisk == ch.Disk.Number, () => { W.OtherDisk = ch.Disk.Number; UpdateNav(); });
            card.IsEnabled = ch.Eligible;
            sp.Children.Add(card);
        }
        if (list.Count == 0) sp.Children.Add(Ui.Note("warn", "다른 디스크가 없습니다"));
        sp.Children.Add(Ui.T("기존 파티션을 지워서 공간을 만들고 싶다면 Windows의 '디스크 관리'에서 직접 지운 뒤 다시 확인하세요. 설치 도우미는 다른 파티션을 지우지 않습니다.",
                             12.5, "Text3", null, new Thickness(4, 2, 0, 0)));
        var re = Ui.Btn("디스크 목록 새로 고침", "Link", async (_, _) => { await LoadFactsAsync(); });
        re.HorizontalAlignment = HorizontalAlignment.Left; re.Margin = new Thickness(4, 8, 0, 0);
        sp.Children.Add(re);
        return sp;
    }

    PageDef Iso() => new()
    {
        Key = "iso", Step = "ISO 파일",
        CanNext = () => !W.UseLocalIso || (File.Exists(W.LocalIso) && (HasSidecar(W.LocalIso) || W.UnverifiedOk)) || (W.Choice == StartChoice.IsoOnly && Directory.Exists(W.IsoFolder)),
        Build = () =>
        {
            if (W.Choice == StartChoice.IsoOnly) W.UseLocalIso = false;
            var sp = Page("DelayOS ISO", W.Choice == StartChoice.IsoOnly ? "공식 ISO를 내려받아 저장할 폴더를 고르세요." : "공식 서버에서 내려받거나, 이미 받아 둔 ISO 파일을 쓸 수 있습니다.");
            var local = new StackPanel { Margin = new Thickness(0, 4, 0, 0) };
            sp.Children.Add(Ui.Card("iso", "\uE896", "공식 서버에서 내려받기", $"약 {Units.Gb(Planner.EstimatedIso)}. 받은 뒤 공개된 sha256과 비교합니다. 끊기면 이어받습니다.\n{_cfg.IsoUrl}",
                                    !W.UseLocalIso, () => { W.UseLocalIso = false; FillLocal(); UpdateNav(); }, "추천"));
            if (W.Choice != StartChoice.IsoOnly)
                sp.Children.Add(Ui.Card("iso", "\uE8E5", "가지고 있는 ISO 파일 사용", "내려받아 둔 DelayOS ISO를 씁니다. 같은 폴더에 .sha256 파일이 있으면 확인합니다.",
                                        W.UseLocalIso, () => { W.UseLocalIso = true; FillLocal(); UpdateNav(); }));
            sp.Children.Add(local);
            FillLocal();
            return sp;

            void FillLocal()
            {
                local.Children.Clear();
                if (W.Choice == StartChoice.IsoOnly)
                {
                    local.Children.Add(PathRow(W.IsoFolder, "폴더 고르기", () =>
                    {
                        var d = new Microsoft.Win32.OpenFolderDialog { InitialDirectory = W.IsoFolder };
                        if (d.ShowDialog(this) == true) { W.IsoFolder = d.FolderName; FillLocal(); UpdateNav(); }
                    }));
                    return;
                }
                if (!W.UseLocalIso) return;
                local.Children.Add(PathRow(W.LocalIso.Length > 0 ? W.LocalIso : "선택한 파일 없음", "찾아보기", () =>
                {
                    var d = new Microsoft.Win32.OpenFileDialog { Filter = "ISO 이미지 (*.iso)|*.iso", Title = "DelayOS ISO 고르기" };
                    if (d.ShowDialog(this) == true) { W.LocalIso = d.FileName; W.UnverifiedOk = false; FillLocal(); UpdateNav(); }
                }));
                if (File.Exists(W.LocalIso))
                {
                    if (HasSidecar(W.LocalIso)) local.Children.Add(Ui.Note("ok", "체크섬 파일이 있습니다", text: Path.GetFileName(W.LocalIso) + ".sha256과 비교합니다."));
                    else if (_cfg.AllowUnverifiedLocalIso)
                        local.Children.Add(Ui.Note("warn", "체크섬 파일이 없습니다", Ui.Check("확인하지 않은 ISO를 쓰겠습니다(sha256은 기록에 남깁니다).", W.UnverifiedOk, v => { W.UnverifiedOk = v; UpdateNav(); }),
                                                   "공식 ISO인지 확인할 수 없습니다. 출처를 아는 파일만 쓰세요."));
                }
            }
        },
    };

    static bool HasSidecar(string iso) => File.Exists(iso + ".sha256") || File.Exists(Path.Combine(Path.GetDirectoryName(iso) ?? "", "sha256sums.txt"));

    UIElement PathRow(string path, string button, Action pick)
    {
        var g = new Grid { Margin = new Thickness(0, 4, 0, 10) };
        g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        g.Children.Add(new TextBox { Text = path, IsReadOnly = true, VerticalAlignment = VerticalAlignment.Center });
        var b = Ui.Btn(button, "Ghost", (_, _) => pick(), new Thickness(10, 0, 0, 0));
        Grid.SetColumn(b, 1); g.Children.Add(b);
        return g;
    }

    InstallPlan MakePlan(SystemFacts f, long isoSize)
    {
        if (W.Target == TargetKind.BesideWindows)
        {
            var lim = Planner.BesideWindows(f, W.Mode, isoSize);
            long d = lim.Possible ? Math.Clamp(W.DelayBytes, lim.Min, lim.Max) : W.DelayBytes;
            return Planner.PlanBesideWindows(f, W.Mode, d, isoSize);
        }
        return Planner.PlanOtherDisk(f, W.Mode, W.OtherDisk ?? -1, isoSize);
    }

    PageDef Confirm() => new()
    {
        Key = "confirm", Step = "확인", NextText = "설치 준비 시작",
        CanNext = () => W.BackupAck && (!_facts!.BitLockerOn || W.SuspendBitLocker || W.KeyAck),
        OnNext = () => Task.FromResult(Dlg.Ask(this, "설치 준비를 시작할까요?",
            W.Target == TargetKind.BesideWindows ? "C: 드라이브를 줄이고 설치 파일 파티션을 만듭니다. 중간에 문제가 생기면 지금까지 한 일을 되돌립니다." : "고른 디스크의 빈 공간에 설치 파일 파티션을 만듭니다. 중간에 문제가 생기면 되돌립니다.",
            "시작")),
        Build = () =>
        {
            var f = _facts!;
            var sp = Page("이렇게 진행합니다", "아래 내용을 확인하세요. '설치 준비 시작'을 누르기 전에는 아무것도 바뀌지 않습니다.");
            InstallPlan? plan = null;
            try { plan = MakePlan(PlanFacts(), PlanIsoSize()); }
            catch (PlanException e) { sp.Children.Add(Ui.Note("danger", "계획을 세우지 못했습니다", text: e.Message)); return sp; }
            var disk = f.Disks.First(d => d.Number == plan.DiskNumber);
            var sum = new StackPanel();
            sum.Children.Add(Ui.Row("설치 방식", W.Mode == InstallMode.Full ? "추천 (전체)" : "최소"));
            sum.Children.Add(Ui.Row("설치 위치", W.Target == TargetKind.BesideWindows ? $"Windows 옆에 ({disk.Title})" : disk.Title));
            sum.Children.Add(Ui.Row("DelayOS 크기", $"{Units.Gb(plan.RootBytes)} → 설치 후 {Units.Gb(plan.FinalDelayBytes)}"));
            if (W.Target == TargetKind.BesideWindows) sum.Children.Add(Ui.Row("C: 드라이브", $"{Units.Gb(plan.COldSize)} → {Units.Gb(plan.CNewSize)}"));
            sum.Children.Add(Ui.Row("언어 / 시간대", "한국어 / 서울"));
            sum.Children.Add(Ui.Row("ISO", W.UseLocalIso ? Path.GetFileName(W.LocalIso) : "공식 서버에서 내려받기"));
            sp.Children.Add(Ui.Glass(sum));

            var acts = new StackPanel();
            int n = 1;
            void A(string s) { acts.Children.Add(Ui.T($"{n++}.  {s}", 13.5, "Text1", null, new Thickness(0, 2, 0, 2))); }
            A(W.UseLocalIso ? $"ISO 파일을 확인합니다({W.LocalIso})." : $"ISO를 %ProgramData%\\DelayOS-Setup에 내려받고 sha256을 확인합니다.");
            if (plan.InitializeDisk) A($"빈 디스크 {plan.DiskNumber}을(를) GPT 방식으로 초기화합니다(파티션이 없는 디스크).");
            if (W.Target == TargetKind.BesideWindows)
                A($"Windows 기능(Resize-Partition)으로 C: 드라이브를 {Units.Gb(plan.ShrinkBytes)} 줄입니다. 파일은 지우지 않습니다.");
            A($"빈 공간 끝에 설치 파일 파티션 'DELAYSETUP'({Units.Gb(plan.StagingSize)}, FAT32)을 만들고 ISO의 파일을 복사합니다.");
            A("UEFI 부팅 항목 'DelayOS 설치'를 추가하고, 다음 한 번만 그 항목으로 시작하게 합니다(bcdedit). 원래 부팅 설정은 백업합니다.");
            A($"다시 시작하면 DelayOS 설치 프로그램이 자동 모드로 열리고, {Units.Gb(plan.RootBytes)}의 빈 공간에만 설치합니다. 계정(이름, 암호)은 그때 만듭니다.");
            A("설치가 끝나면 DELAYSETUP을 지우고 그 공간을 DelayOS에 합친 뒤 DelayOS로 다시 시작합니다.");
            sp.Children.Add(Ui.T("할 일", 15, "Text1", FontWeights.SemiBold, new Thickness(2, 8, 0, 6)));
            sp.Children.Add(Ui.Glass(acts));
            sp.Children.Add(Ui.T("그 밖의 파티션(EFI, 복구, 다른 드라이브)은 바꾸지 않습니다. 모든 작업은 " + Log.FilePath + "에 기록됩니다.", 12.5, "Text3", null, new Thickness(2, 0, 0, 10)));

            if (f.BitLockerOn)
            {
                var bl = new StackPanel();
                bl.Children.Add(Ui.Check("다시 시작하는 동안 BitLocker 보호를 일시 중지합니다(권장, Windows가 3번 시작하면 저절로 다시 켜짐).", W.SuspendBitLocker, v => { W.SuspendBitLocker = v; UpdateNav(); }));
                var keyRow = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 8, 0, 0) };
                keyRow.Children.Add(Ui.Btn("복구 키 보기", "Ghost", (_, _) => ShowRecoveryKey()));
                bl.Children.Add(keyRow);
                bl.Children.Add(Ui.Check("복구 키를 따로 적어 두었습니다.", W.KeyAck, v => { W.KeyAck = v; UpdateNav(); }));
                sp.Children.Add(Ui.Note("warn", "C: 드라이브에 BitLocker가 켜져 있습니다", bl,
                    "부팅 설정이 바뀌면 다음 Windows 시작 때 BitLocker 복구 키를 물을 수 있습니다. 일시 중지하지 않으려면 복구 키를 반드시 적어 두세요."));
            }
            if (f.FastStartup)
                sp.Children.Add(Ui.Note("warn", "Windows '빠른 시작'이 켜져 있습니다",
                    Ui.Check("빠른 시작을 끕니다(권장).", W.DisableFastStartup, v => W.DisableFastStartup = v),
                    "빠른 시작은 Windows를 완전히 끄지 않아 두 운영 체제를 오갈 때 디스크와 시계 문제가 생길 수 있습니다."));
            if (f.SecureBoot)
                sp.Children.Add(Ui.Note("info", "Secure Boot가 켜져 있습니다(끄지 않아도 됩니다)", text:
                    "처음 시작할 때 파란 화면이 나오면 PC마다 한 번 DelayOS 키를 등록합니다: Enter → 아무 키 → Enroll key from disk → DELAYSETUP → delayos-general-ca.cer → Continue → Yes → Reboot. " +
                    "등록 뒤 다시 시작되면 설치가 이어집니다."));
            sp.Children.Add(Ui.Note("info", "중요한 파일은 미리 백업하세요", Ui.Check("중요한 파일을 백업했습니다.", W.BackupAck, v => { W.BackupAck = v; UpdateNav(); }),
                "디스크 작업은 Windows의 공식 기능만 쓰지만, 정전이나 디스크 고장에는 백업이 가장 안전합니다."));
            return sp;
        },
    };

    void ShowRecoveryKey()
    {
        if (_demo) { Dlg.Info(this, "BitLocker 복구 키", "데모 화면입니다. 실제 PC에서는 아래에 48자리 복구 키가 나옵니다.", "123456-123456-123456-123456-123456-123456-123456-123456"); return; }
        try
        {
            // never logged (secret: true)
            var r = Proc.Run(Proc.Tool("manage-bde.exe"), new[] { "-protectors", "-get", Environment.GetEnvironmentVariable("SystemDrive") ?? "C:", "-Type", "RecoveryPassword" }, 60_000, secret: true);
            var keys = System.Text.RegularExpressions.Regex.Matches(r.Out, @"\d{6}(-\d{6}){7}").Select(m => m.Value).Distinct().ToList();
            if (keys.Count == 0) Dlg.Info(this, "BitLocker 복구 키", "복구 키(숫자 암호)를 찾지 못했습니다. Microsoft 계정(aka.ms/myrecoverykey)에 저장되어 있을 수 있습니다.");
            else Dlg.Info(this, "BitLocker 복구 키", "종이에 적거나 사진으로 남겨 두세요. 이 키는 기록 파일에 저장하지 않습니다.", string.Join("\n", keys));
        }
        catch (Exception e) { Dlg.Info(this, "BitLocker 복구 키", e.Message); }
    }

    PageDef UsbPick() => new()
    {
        Key = "usb", Step = "USB 선택", NextText = "USB에 쓰기",
        CanNext = () => W.Usb != null,
        OnNext = () => Task.FromResult(Dlg.Ask(this, "USB의 모든 데이터를 지웁니다",
            $"{W.Usb!.Title}\n버스: {W.Usb.BusType}, 디스크 번호 {W.Usb.Number}\n\n이 장치에 있는 모든 파일과 파티션이 지워지고 DelayOS 설치 USB가 됩니다. 되돌릴 수 없습니다.",
            "지우고 쓰기", "취소", danger: true)),
        Build = () =>
        {
            var sp = Page("USB 장치를 고르세요", "USB 메모리나 SD 카드만 보입니다. 내장 디스크에는 절대 쓰지 않습니다.");
            var list = UsbRules.Candidates(_facts?.Disks ?? new(), Math.Max(PlanIsoSize(), 1));
            if (W.Usb != null && !list.Any(d => d.Number == W.Usb.Number && d.UniqueId == W.Usb.UniqueId)) W.Usb = null;
            foreach (var d in list)
            {
                var vols = string.Join(", ", d.Partitions.Where(p => p.DriveLetter.Length > 0).Select(p => p.DriveLetter + ":"));
                sp.Children.Add(Ui.Card("usb", "\uE88E", d.Title, $"{d.BusType}{(vols.Length > 0 ? " · " + vols : "")} · 모든 데이터가 지워집니다", W.Usb?.Number == d.Number, () => { W.Usb = d; UpdateNav(); }));
            }
            if (list.Count == 0) sp.Children.Add(Ui.Note("warn", "쓸 수 있는 USB 장치가 없습니다", text: $"{Units.Gb(PlanIsoSize() + 64 * Units.MiB)} 이상인 USB 메모리를 꽂고 '새로 고침'을 누르세요."));
            var re = Ui.Btn("새로 고침", "Ghost", async (_, _) => { await LoadFactsAsync(); }, new Thickness(0, 6, 0, 0));
            re.HorizontalAlignment = HorizontalAlignment.Left;
            sp.Children.Add(re);
            sp.Children.Add(Ui.T("ISO를 그대로 기록합니다(Rufus의 'DD 이미지 모드'와 같음). 쓴 뒤 다시 읽어 sha256을 확인합니다.", 12.5, "Text3", null, new Thickness(2, 12, 0, 0)));
            return sp;
        },
    };

    // ---------------------------------------------------------------------------------- work
    PageDef Work(string step) => new()
    {
        Key = "work", Step = step, NoBack = true, NoNext = true,
        Build = () =>
        {
            var sp = Page(W.Choice == StartChoice.Usb ? "USB를 만드는 중" : W.Choice == StartChoice.IsoOnly ? "ISO를 내려받는 중" : "설치를 준비하는 중",
                          "PC를 끄지 마세요. 창은 최소화해도 됩니다.");
            _bar = new ProgressBar { Minimum = 0, Maximum = 1000, Margin = new Thickness(0, 10, 0, 10) };
            _status = Ui.T("시작하는 중…", 16, "Text1", FontWeights.SemiBold);
            _detail = Ui.T("", 13, "Text2");
            _logLines = new StackPanel();
            var box = new StackPanel { Children = { _status, _bar, _detail } };
            sp.Children.Add(Ui.Glass(box, new Thickness(22, 18, 22, 18)));
            sp.Children.Add(Ui.T("기록", 13, "Text3", null, new Thickness(2, 10, 0, 4)));
            sp.Children.Add(Ui.Glass(_logLines, new Thickness(16, 10, 16, 10)));
            var cancel = Ui.Btn("취소", "Ghost", (_, _) => _cts?.Cancel(), new Thickness(0, 6, 0, 0));
            cancel.HorizontalAlignment = HorizontalAlignment.Left;
            sp.Children.Add(cancel);
            if (!_screenshotMode) Dispatcher.BeginInvoke(async () => await RunWorkAsync(), DispatcherPriority.Background);
            return sp;
        },
    };

    bool _screenshotMode;

    void OnLog(string line) => Dispatcher.BeginInvoke(() =>
    {
        if (_logLines == null) return;
        var first = line.Split('\n')[0];
        if (first.StartsWith("  ") || first.StartsWith("PowerShell")) return;
        _logLines.Children.Add(Ui.T(first.Length > 140 ? first[..140] + "…" : first, 12, "Text2"));
        while (_logLines.Children.Count > 7) _logLines.Children.RemoveAt(0);
    });

    void Report(Progress p) => Dispatcher.BeginInvoke(() =>
    {
        if (_bar == null) return;
        if (p.Total > 0) _bar.Value = 1000.0 * p.Done / p.Total;
        if (p.Text.Length > 0) _status!.Text = p.Text;
    });

    bool _closing;

    async Task RunWorkAsync()
    {
        // one run at a time: a refresh of the PC facts that ends on this page renders it again
        if (_busy) return;
        _busy = true; UpdateNav();
        _cts = new CancellationTokenSource();
        Log.Line += OnLog;
        try
        {
            string iso = await ObtainIsoAsync(_cts.Token);
            _cts.Token.ThrowIfCancellationRequested();     // cancelled while the ISO was being checked: do not begin the disk work
            switch (W.Choice)
            {
                case StartChoice.IsoOnly:
                    break;
                case StartChoice.Usb:
                    // device I/O and PowerShell calls block: off the UI thread (the window froze during the read-back, wintest VM)
                    var usbProgress = new Progress<Progress>(Report); var usb = W.Usb!; var tok = _cts.Token;
                    await Task.Run(() => UsbWriter.WriteAsync(iso, usb, W.IsoSha, usbProgress, tok, _demo));
                    break;
                default:
                    var facts = _demo ? _facts! : await Task.Run(Probe.Read, _cts.Token);
                    _facts = facts;
                    var plan = MakePlan(facts, _demo ? Planner.EstimatedIso : Preparer.IsoSize(iso));
                    Log.Write($"최종 계획: DelayOS {Units.Gb(plan.RootBytes)}, 설치 파일 {Units.Gb(plan.StagingSize)}, C: {plan.COldSize} -> {plan.CNewSize}");
                    var prep = new Preparer(new Progress<Progress>(Report), _demo);
                    var popt = new PrepOptions { SuspendBitLocker = W.SuspendBitLocker, DisableFastStartup = W.DisableFastStartup }; var ptok = _cts.Token;
                    await Task.Run(() => prep.RunAsync(plan, iso, popt, ptok));
                    break;
            }
            _busy = false;
            _idx++; Render();
        }
        catch (Exception e)
        {
            _busy = false;
            Log.Error("작업", e);
            W.Error = e is OperationCanceledException ? "취소했습니다." : e.Message;
            // what the undo could not put back is still in the journal: say so, and go to the page
            // with "모두 되돌리기" instead of the wizard, whose next attempt would start over it
            Journal? left = null;
            if (!_demo && W.Choice == StartChoice.Install) { try { left = Journal.Load(); } catch { } }
            bool undone = left == null || left.Done.Count == 0 || left.Plan == null;
            if (!_closing || !undone)
                Dlg.Info(this, e is OperationCanceledException ? "취소했습니다" : "완료하지 못했습니다",
                         (e is OperationCanceledException ? "작업을 멈췄습니다." : e.Message)
                         + (W.Choice == StartChoice.Install ? (undone ? "\n\n지금까지 한 디스크 작업은 되돌렸습니다." : "\n\n일부는 되돌리지 못했습니다. 다음 화면의 '모두 되돌리기'로 다시 시도하세요.") : "")
                         + "\n\n기록: " + Log.FilePath);
            if (!undone) { _pending = left; _closing = false; SetFlow(AfterRebootFlow()); }
            else { _idx = Math.Max(0, _idx - 1); Render(); }
        }
        finally
        {
            Log.Line -= OnLog; _busy = false; UpdateNav();
            if (_closing) Close();
        }
    }

    async Task<string> ObtainIsoAsync(CancellationToken ct)
    {
        if (_demo)
        {
            for (int i = 0; i <= 100; i += 2) { ct.ThrowIfCancellationRequested(); Report(new Progress(i, 100, 0, $"ISO를 내려받는 중… (데모) {i}%")); await Task.Delay(30, ct); }
            W.IsoPath = W.UseLocalIso && W.LocalIso.Length > 0 ? W.LocalIso : Path.Combine(W.IsoFolder, _cfg.IsoFileName);
            return W.IsoPath;
        }
        if (W.UseLocalIso)
        {
            Report(new Progress(0, 1, 0, "ISO 파일의 sha256을 계산하는 중…"));
            string got = await Downloader.Sha256Async(W.LocalIso, new Progress<Progress>(p => Report(p with { Text = $"ISO 파일 확인 중… {Units.Gb(p.Done)} / {Units.Gb(p.Total)}" })), ct);
            Log.Write($"ISO {W.LocalIso} sha256 {got}");
            string? want = null;
            foreach (var side in new[] { W.LocalIso + ".sha256", Path.Combine(Path.GetDirectoryName(W.LocalIso) ?? "", "sha256sums.txt") })
                if (File.Exists(side)) { want = Checksums.Find(File.ReadAllText(side), Path.GetFileName(W.LocalIso)); if (want != null) break; }
            if (want != null && want != got) throw new InvalidDataException("ISO 파일의 sha256이 체크섬 파일과 다릅니다. 손상되었거나 다른 파일입니다.");
            if (want == null && !W.UnverifiedOk) throw new InvalidDataException("체크섬 파일이 없습니다.");
            Log.Write(want != null ? "체크섬 일치" : "체크섬 없이 사용 (사용자가 확인함)");
            W.IsoSha = got; W.IsoPath = W.LocalIso;
            return W.LocalIso;
        }
        string dir = W.Choice == StartChoice.IsoOnly ? W.IsoFolder : Path.Combine(Log.Dir, "download");
        var dl = new Progress<Progress>(p =>
        {
            string speed = p.BytesPerSec > 0 ? $" · {p.BytesPerSec / Units.MiB:0.0} MB/s" : "";
            string eta = p.BytesPerSec > 0 && p.Total > 0 ? $" · 남은 시간 약 {TimeSpan.FromSeconds((p.Total - p.Done) / p.BytesPerSec):h\\:mm\\:ss}" : "";
            Report(p with { Text = p.Text.Length > 0 ? p.Text : $"ISO를 내려받는 중… {Units.Gb(p.Done)} / {(p.Total > 0 ? Units.Gb(p.Total) : "?")}{speed}{eta}" });
        });
        var hash = new Progress<Progress>(p => Report(p with { Text = $"sha256 확인 중… {Units.Gb(p.Done)} / {Units.Gb(p.Total)}" }));
        string iso = await Downloader.GetVerifiedIsoAsync(_cfg, dir, dl, hash, ct);
        W.IsoPath = iso;
        W.IsoSha = File.Exists(iso + ".verified") ? File.ReadAllText(iso + ".verified").Trim() : "";
        return iso;
    }

    // ---------------------------------------------------------------------------------- end pages
    PageDef Finish() => new()
    {
        Key = "finish", Step = "다시 시작", NoBack = true, NextText = "지금 다시 시작",
        OnNext = () =>
        {
            Log.Write("사용자가 다시 시작을 눌렀습니다");
            if (_demo) { Dlg.Info(this, "데모", "실제 PC라면 지금 다시 시작합니다."); return Task.FromResult(false); }
            Proc.Run(Proc.Tool("shutdown.exe"), new[] { "/r", "/t", "5", "/c", "DelayOS 설치를 위해 다시 시작합니다." });
            return Task.FromResult(false);
        },
        Build = () =>
        {
            var sp = Page("준비가 끝났습니다", "다시 시작하면 나머지는 저절로 진행됩니다. 20~40분쯤 걸립니다.");
            var list = new StackPanel();
            int n = 1;
            void A(string s) { list.Children.Add(Ui.T($"{n++}.  {s}", 13.5, "Text1", null, new Thickness(0, 3, 0, 3))); }
            if (_facts?.SecureBoot == true) A("파란 화면(Shim UEFI key management)이 나오면 DelayOS 키를 한 번 등록합니다: Enter → 아무 키 → Enroll key from disk → DELAYSETUP → delayos-general-ca.cer → Continue → Yes → Reboot.");
            A("DelayOS 설치 화면이 열리고 진행 상황이 한국어로 나옵니다. 그동안 사용자 이름과 암호를 정합니다.");
            A("설치가 끝나면 설치 파일 파티션을 정리하고 DelayOS로 다시 시작합니다.");
            A("DelayOS에 처음 들어가면 환영 앱이 열립니다. Windows는 PC를 켤 때 부팅 메뉴(DelayOS 시작 화면에서 Shift)나 펌웨어 부팅 메뉴에서 고릅니다.");
            sp.Children.Add(Ui.Glass(list, new Thickness(20, 14, 20, 14)));
            sp.Children.Add(Ui.Note("info", "지금 다시 시작하지 않아도 됩니다", text: "다음에 PC를 다시 시작할 때 한 번 설치가 시작됩니다. 설치 전에 Windows가 다시 열리면 이 도우미가 열려 다시 시도하거나 되돌릴 수 있습니다."));
            var undo = Ui.Btn("설치하지 않고 모두 되돌리기", "Link", (_, _) => UndoPending());
            undo.HorizontalAlignment = HorizontalAlignment.Left; undo.Margin = new Thickness(4, 6, 0, 0);
            sp.Children.Add(undo);
            return sp;
        },
    };

    async void UndoPending()
    {
        if (!Dlg.Ask(this, "모두 되돌릴까요?", "부팅 항목과 설치 파일 파티션을 지우고 C: 드라이브를 원래 크기로 되돌립니다.", "되돌리기", danger: true)) return;
        if (_demo) { Dlg.Info(this, "데모", "실제 PC라면 지금 되돌립니다."); return; }
        var j = Journal.Load();
        if (j == null) { Dlg.Info(this, "되돌리기", "되돌릴 작업 기록이 없습니다."); return; }
        _busy = true; IsEnabled = false;
        List<string> left;
        try { left = await Task.Run(() => Preparer.Rollback(j)); }
        finally { _busy = false; IsEnabled = true; }
        Dlg.Info(this, "되돌리기", left.Count == 0 ? "모두 되돌렸습니다." : "되돌리지 못한 것: " + string.Join(", ", left) + "\n기록: " + Log.FilePath);
        if (left.Count == 0) Close();
    }

    PageDef Done() => new()
    {
        Key = "done", Step = "완료", NoBack = true, NextText = "닫기",
        OnNext = () => { Close(); return Task.FromResult(false); },
        Build = () =>
        {
            if (W.Choice == StartChoice.Usb)
            {
                var sp = Page("USB를 만들었습니다", "설치할 PC에 USB를 꽂고, 켤 때 부팅 메뉴(F12, F11, F8, Esc 등)에서 USB를 고르세요.");
                sp.Children.Add(Ui.Note("ok", "쓴 내용을 다시 읽어 확인했습니다", text: "sha256: " + W.IsoSha));
                // every PC with Secure Boot on needs the key once
                    sp.Children.Add(Ui.Note("info", "Secure Boot를 켠 PC", text: "처음 한 번 파란 화면에서 키를 등록합니다: Enter → 아무 키 → Enroll key from disk → USB → delayos-general-ca.cer → Continue → Yes → Reboot."));
                return sp;
            }
            var s2 = Page("ISO를 내려받았습니다", "공개된 sha256과 일치합니다.");
            s2.Children.Add(Ui.Glass(new StackPanel { Children = { Ui.Row("파일", W.IsoPath), Ui.Row("sha256", W.IsoSha) } }));
            var open = Ui.Btn("폴더 열기", "Ghost", (_, _) => { try { Process.Start("explorer.exe", "/select,\"" + W.IsoPath + "\""); } catch { } });
            open.HorizontalAlignment = HorizontalAlignment.Left;
            s2.Children.Add(open);
            return s2;
        },
    };

    PageDef Uninstall() => new()
    {
        Key = "uninstall", Step = "제거", NextText = "디스크 관리 열기",
        OnNext = () => { try { Process.Start(new ProcessStartInfo("diskmgmt.msc") { UseShellExecute = true }); } catch { } return Task.FromResult(false); },
        Build = () =>
        {
            var sp = Page("DelayOS 제거", "DelayOS를 지우고 그 공간을 Windows로 돌려주는 방법입니다(docs/windows-setup.md의 '제거').");
            var list = new StackPanel();
            int n = 1;
            void A(string s) { list.Children.Add(Ui.T($"{n++}.  {s}", 13.5, "Text1", null, new Thickness(0, 3, 0, 3))); }
            A("DelayOS에서 필요한 파일을 Windows에서 보이는 곳(USB, 클라우드)으로 옮깁니다.");
            A("디스크 관리에서 C: 드라이브 바로 뒤의 DelayOS 파티션(파일 시스템 없음/RAW, 'DelayOS')과 복구 파티션(2 GB, DELAYOS-RE)을 마우스 오른쪽 버튼 → '볼륨 삭제'로 지웁니다. 다른 파티션은 건드리지 마세요.");
            A("C: 드라이브를 마우스 오른쪽 버튼 → '볼륨 확장'으로 빈 공간을 합칩니다.");
            A("관리자 명령 프롬프트에서 EFI 파티션의 DelayOS 부트로더를 지웁니다: mountvol S: /s → rmdir /s /q S:\\EFI\\DelayOS → mountvol S: /d");
            A("부팅 항목을 지웁니다: bcdedit /enum firmware 에서 'DelayOS'와 'DelayOS Recovery' 항목의 {GUID}를 찾아 bcdedit /delete {GUID}");
            sp.Children.Add(Ui.Glass(list, new Thickness(20, 14, 20, 14)));
            sp.Children.Add(Ui.Note("warn", "지운 파티션은 되살릴 수 없습니다", text: "파티션 크기와 위치를 보고 DelayOS 파티션이 맞는지 꼭 확인하세요. Windows 부팅이 DelayOS의 부트로더를 거치지 않으므로 Windows는 그대로 시작됩니다."));
            return sp;
        },
    };

    PageDef AfterReboot() => new()
    {
        Key = "after", Step = "설치 확인", NoBack = true, NoNext = true,
        Build = () =>
        {
            var j = _pending!;
            var sp = Page("DelayOS 설치 상태", "Windows가 다시 시작되었습니다.");
            (bool installed, bool there, string report) st = (false, true, "");
            // only a complete preparation (boot entry made) can have been installed: for an interrupted one
            // "DELAYSETUP not found" means it was never made, not that DelayOS removed it after installing
            bool complete = j.Has(Steps.BcdCreated) && j.Has(Steps.BootSequenceSet);
            if (!_demo && complete) { try { st = Preparer.CheckAfterReboot(j); } catch (Exception e) { Log.Error("상태 확인", e); } }
            else if (_demo) st = (false, true, "오류: 설치 파일 파티션 앞의 빈 공간이 계획과 다릅니다 (데모)");
            if (st.installed)
            {
                sp.Children.Add(Ui.Note("ok", "DelayOS가 설치되었습니다", text: "설치 파일 파티션은 정리되었습니다. PC를 켤 때 DelayOS가 먼저 시작됩니다. Windows는 DelayOS 부팅 메뉴(Shift)나 펌웨어 부팅 메뉴에서 고르세요."));
                var ok = Ui.Btn("확인", "Primary", (_, _) => { try { Preparer.FinishInstalled(j); } catch (Exception e) { Log.Error("마무리", e); } Close(); });
                ok.HorizontalAlignment = HorizontalAlignment.Left;
                sp.Children.Add(ok);
                return sp;
            }
            sp.Children.Add(Ui.Note("warn", "DelayOS 설치가 아직 끝나지 않았습니다", text:
                "설치 프로그램이 시작되지 않았거나 중간에 멈췄습니다. 디스크는 준비한 상태 그대로입니다." + (j.LastError.Length > 0 ? "\n마지막 오류: " + j.LastError : "")));
            if (st.report.Length > 0) sp.Children.Add(Ui.Note("info", "DelayOS 설치 프로그램의 보고", text: st.report.Length > 900 ? st.report[..900] + " …" : st.report));
            var row = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 8, 0, 0) };
            if (complete || _demo)
                row.Children.Add(Ui.Btn("다시 시작해서 설치", "Primary", (_, _) =>
                {
                    if (_demo) { Dlg.Info(this, "데모", "실제 PC라면 다시 시작합니다."); return; }
                    try { Preparer.RearmBoot(j); Proc.Run(Proc.Tool("shutdown.exe"), new[] { "/r", "/t", "5" }); }
                    catch (Exception e) { Dlg.Info(this, "다시 시도할 수 없습니다", e.Message); }
                }, new Thickness(0, 0, 10, 0)));
            row.Children.Add(Ui.Btn("모두 되돌리기", complete || _demo ? "Ghost" : "Primary", (_, _) => UndoPending()));
            sp.Children.Add(row);
            sp.Children.Add(Ui.T("PC가 설치 프로그램 대신 Windows로 바로 시작된다면 펌웨어 부팅 메뉴(F12/F11/F8)에서 'DelayOS 설치'를 고르세요. 기록: " + Log.FilePath, 12.5, "Text3", null, new Thickness(2, 12, 0, 0)));
            return sp;
        },
    };

    // ================================================================================== screenshots
    public int RenderScreenshots(Application app, string dir)
    {
        _screenshotMode = true;
        Directory.CreateDirectory(dir);
        _facts = MockSystem.Facts();
        Left = -20000; Top = -20000; ShowActivated = false; ShowInTaskbar = false;
        app.MainWindow = this;
        Show();
        void Shot(string name)
        {
            _root.UpdateLayout();
            Dispatcher.Invoke(() => { }, DispatcherPriority.ApplicationIdle);
            _root.Measure(new Size(_root.ActualWidth, _root.ActualHeight));
            const double scale = 1.5;
            var rtb = new RenderTargetBitmap((int)(ActualWidth * scale), (int)(ActualHeight * scale), 96 * scale, 96 * scale, PixelFormats.Pbgra32);
            rtb.Render(this);
            var enc = new PngBitmapEncoder();
            enc.Frames.Add(BitmapFrame.Create(rtb));
            using var fs = File.Create(Path.Combine(dir, name + ".png"));
            enc.Save(fs);
            Log.Write("화면 저장: " + name);
        }
        W.Choice = StartChoice.Install; SetFlow(InstallFlow());
        Shot("01-welcome");
        _idx = 1; Render(); Shot("02-mode");
        _idx = 2; Render(); Shot("03-where-beside-windows");
        W.Target = TargetKind.OtherDisk; W.OtherDisk = 1; Render(); Shot("04-where-other-drive");
        W.Target = TargetKind.BesideWindows;
        _idx = 3; Render(); Shot("05-iso");
        W.BackupAck = true; W.SuspendBitLocker = true;
        _idx = 4; Render(); Shot("06-confirm");
        _scroll.ScrollToBottom(); _root.UpdateLayout(); Shot("07-confirm-warnings");
        _idx = 5; Render();
        Report(new Progress(463, 1000, 0, "설치 파일을 복사하는 중… 2.4 GB / 5 GB"));
        Dispatcher.Invoke(() => { }, DispatcherPriority.ApplicationIdle);
        foreach (var l in new[] { "ISO 확인: 공개된 sha256과 일치", "C: 931 GB -> 832 GB", "설치 파일 파티션: 번호 5, DELAYSETUP (F:)", "복사 중: arch/x86_64/airootfs.sfs" }) OnLog(l);
        Dispatcher.Invoke(() => { }, DispatcherPriority.ApplicationIdle);
        Shot("08-preparing");
        _idx = 6; Render(); Shot("09-ready-restart");
        W.Choice = StartChoice.Usb; _flow = InstallFlow(); _idx = 2; W.Usb = _facts.Disks.First(d => d.IsUsbLike); Render(); Shot("10-usb-pick");
        _pending = new Journal { Plan = new InstallPlan(), Status = "ready" };
        SetFlow(AfterRebootFlow()); Shot("11-after-reboot-pending");
        W.Choice = StartChoice.Uninstall; _flow = InstallFlow(); _idx = 1; Render(); Shot("12-uninstall");
        Close();
        return 0;
    }
}
