// Small builders for the code-built pages (keeps MainWindow readable) and the glass dialog.
using System;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Effects;

namespace DelayOS.Setup.UI;

public static class Ui
{
    public static Brush B(string key) => (Brush)Application.Current.Resources[key];
    public static Style S(string key) => (Style)Application.Current.Resources[key];

    public static TextBlock T(string text, double size = 14, string color = "Text1", FontWeight? weight = null, Thickness? margin = null) => new()
    {
        Text = text, FontSize = size, Foreground = B(color), FontWeight = weight ?? FontWeights.Normal,
        Margin = margin ?? new Thickness(0), TextWrapping = TextWrapping.Wrap, LineHeight = size * 1.45,
    };

    public static TextBlock H(string text) => T(text, 24, "Text1", FontWeights.Bold, new Thickness(0, 0, 0, 6));
    public static TextBlock Sub(string text) => T(text, 14, "Text2", null, new Thickness(0, 0, 0, 18));

    public static Border Glass(UIElement child, Thickness? pad = null, Thickness? margin = null) => new()
    {
        Child = child, CornerRadius = new CornerRadius(16), Background = B("Glass"), BorderBrush = B("Rim"), BorderThickness = new Thickness(1),
        Padding = pad ?? new Thickness(18, 14, 18, 14), Margin = margin ?? new Thickness(0, 0, 0, 10),
    };

    /// <summary>Warning / info box with a coloured left accent.</summary>
    public static Border Note(string kind, string title, UIElement? body = null, string? text = null)
    {
        var sp = new StackPanel();
        string col = kind == "danger" ? "Danger" : kind == "warn" ? "Warn" : kind == "ok" ? "Ok" : "AccentHover";
        var head = new StackPanel { Orientation = Orientation.Horizontal };
        head.Children.Add(new TextBlock { Text = kind == "info" ? "" : kind == "ok" ? "" : "", FontFamily = new FontFamily("Segoe MDL2 Assets"),
                                          Foreground = B(col), FontSize = 15, Margin = new Thickness(0, 2, 10, 0), VerticalAlignment = VerticalAlignment.Top });
        head.Children.Add(T(title, 14, "Text1", FontWeights.SemiBold));
        sp.Children.Add(head);
        if (text != null) sp.Children.Add(T(text, 13, "Text2", null, new Thickness(25, 4, 0, 0)));
        if (body != null) { if (body is FrameworkElement fe) fe.Margin = new Thickness(25, 6, 0, 0); sp.Children.Add(body); }
        return new Border
        {
            Child = sp, CornerRadius = new CornerRadius(14), Padding = new Thickness(16, 12, 16, 12), Margin = new Thickness(0, 0, 0, 10),
            Background = B(kind == "danger" ? "DangerSoft" : kind == "warn" ? "WarnSoft" : "Glass"),
            BorderBrush = B(kind == "danger" ? "Danger" : kind == "warn" ? "Warn" : "Rim"), BorderThickness = new Thickness(kind is "danger" or "warn" ? 1 : 1),
        };
    }

    public static Button Btn(string text, string style, RoutedEventHandler click, Thickness? margin = null)
    {
        // the implicit TextBlock style (UiFont) would replace the icon font of caption glyphs
        object content = style == "Caption" ? new TextBlock { Text = text, FontFamily = new FontFamily("Segoe MDL2 Assets"), FontSize = 10, Foreground = B("Text2") } : text;
        var b = new Button { Content = content, Style = S(style), Margin = margin ?? new Thickness(0) };
        b.Click += click;
        return b;
    }

    /// <summary>A selectable card: icon glyph, title, description.</summary>
    public static RadioButton Card(string group, string glyph, string title, string desc, bool isChecked, Action onCheck, string? badge = null)
    {
        var g = new Grid();
        g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        var icon = new Border
        {
            Width = 42, Height = 42, CornerRadius = new CornerRadius(12), Margin = new Thickness(0, 0, 14, 0), VerticalAlignment = VerticalAlignment.Top,
            Background = new LinearGradientBrush((Color)ColorConverter.ConvertFromString("#6480FF"), (Color)ColorConverter.ConvertFromString("#3350D8"), 45),
            Child = new TextBlock { Text = glyph, FontFamily = new FontFamily("Segoe MDL2 Assets"), FontSize = 18, Foreground = Brushes.White,
                                    HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center },
        };
        g.Children.Add(icon);
        var sp = new StackPanel();
        var titleRow = new StackPanel { Orientation = Orientation.Horizontal };
        titleRow.Children.Add(T(title, 15.5, "Text1", FontWeights.SemiBold));
        if (badge != null)
            titleRow.Children.Add(new Border
            {
                CornerRadius = new CornerRadius(8), Background = B("AccentSoft"), Padding = new Thickness(8, 1, 8, 2), Margin = new Thickness(8, 1, 0, 0),
                VerticalAlignment = VerticalAlignment.Center, Child = T(badge, 11.5, "Text1", FontWeights.SemiBold),
            });
        sp.Children.Add(titleRow);
        sp.Children.Add(T(desc, 13, "Text2", null, new Thickness(0, 3, 0, 0)));
        Grid.SetColumn(sp, 1);
        g.Children.Add(sp);
        var rb = new RadioButton { GroupName = group, Style = S("Card"), Content = g, IsChecked = isChecked };
        rb.Checked += (_, _) => onCheck();
        return rb;
    }

    public static CheckBox Check(string text, bool value, Action<bool> changed)
    {
        var c = new CheckBox { Content = T(text, 13.5), IsChecked = value };
        c.Checked += (_, _) => changed(true);
        c.Unchecked += (_, _) => changed(false);
        return c;
    }

    public static Grid Row(string left, string right, string rightColor = "Text1")
    {
        var g = new Grid { Margin = new Thickness(0, 3, 0, 3) };
        g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(150) });
        g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        g.Children.Add(T(left, 13.5, "Text2"));
        var r = T(right, 13.5, rightColor, FontWeights.SemiBold);
        Grid.SetColumn(r, 1);
        g.Children.Add(r);
        return g;
    }

    /// <summary>The DelayOS mark ("물결 구"), the paths of profile/airootfs/usr/share/delayos/logo/delayos-on-dark.svg.</summary>
    public static FrameworkElement Logo(double size, Thickness margin)
    {
        var c = new Canvas { Width = 64, Height = 64 };
        void P(string d, string a, string b) => c.Children.Add(new System.Windows.Shapes.Path
        {
            Data = Geometry.Parse(d),
            Fill = new LinearGradientBrush((Color)ColorConverter.ConvertFromString(a), (Color)ColorConverter.ConvertFromString(b), new Point(0, 0), new Point(1, 1)),
        });
        P("M7.39 18.64C11.56 17.81 15.73 18.01 19.91 19.1C24.08 20.19 28.25 22.03 32.42 23.23C36.59 24.42 40.76 24.83 44.93 24.14C49.1 23.45 53.27 21.74 57.44 20.31A28 28 0 0 0 7.39 18.64Z", "#C5CEFF", "#A9B8FF");
        P("M5.69 22.43C10.1 21.31 14.51 21.23 18.92 22.26C23.33 23.28 27.74 25.26 32.15 26.55C36.57 27.84 40.98 28.26 45.39 27.46C49.8 26.66 54.21 24.75 58.62 23.32A28 28 0 0 1 59.77 35.58C55.14 34.38 50.52 34.33 45.89 35.47C41.26 36.6 36.64 38.73 32.01 39.96C27.38 41.19 22.75 41.29 18.13 40.19C13.5 39.09 8.87 36.96 4.25 35.7A28 28 0 0 1 5.69 22.43Z", "#7C93FF", "#5B77FF");
        P("M4.97 39.31C9.49 40.62 14 42.66 18.52 43.68C23.03 44.7 27.55 44.55 32.06 43.34C36.58 42.14 41.09 40.08 45.61 38.94C50.12 37.79 54.64 37.74 59.16 38.82A28 28 0 0 1 4.97 39.31Z", "#4D6BFE", "#3350D8");
        return new Viewbox { Width = size, Height = size, Child = c, Margin = margin };
    }

    public static Brush WindowBackground()
    {
        var g = new DrawingGroup();
        g.Children.Add(new GeometryDrawing(new LinearGradientBrush((Color)ColorConverter.ConvertFromString("#0B1022"), (Color)ColorConverter.ConvertFromString("#121B3D"), 35),
                                           null, new RectangleGeometry(new Rect(0, 0, 1, 1))));
        var glow = new RadialGradientBrush { GradientOrigin = new Point(0.85, 0.05), Center = new Point(0.85, 0.05), RadiusX = 0.7, RadiusY = 0.8 };
        glow.GradientStops.Add(new GradientStop(Color.FromArgb(0x55, 0x4D, 0x6B, 0xFE), 0));
        glow.GradientStops.Add(new GradientStop(Color.FromArgb(0x00, 0x4D, 0x6B, 0xFE), 1));
        g.Children.Add(new GeometryDrawing(glow, null, new RectangleGeometry(new Rect(0, 0, 1, 1))));
        var glow2 = new RadialGradientBrush { GradientOrigin = new Point(0.05, 1), Center = new Point(0.05, 1), RadiusX = 0.6, RadiusY = 0.6 };
        glow2.GradientStops.Add(new GradientStop(Color.FromArgb(0x30, 0x7C, 0x93, 0xFF), 0));
        glow2.GradientStops.Add(new GradientStop(Color.FromArgb(0x00, 0x7C, 0x93, 0xFF), 1));
        g.Children.Add(new GeometryDrawing(glow2, null, new RectangleGeometry(new Rect(0, 0, 1, 1))));
        return new DrawingBrush(g) { Stretch = Stretch.Fill };
    }
}

/// <summary>Glass message box (confirmations, errors, the BitLocker recovery key).</summary>
public sealed class Dlg : Window
{
    bool _result;

    Dlg(Window? owner, string title, string body, string yes, string? no, bool danger, string? mono)
    {
        Owner = owner; WindowStyle = WindowStyle.None; AllowsTransparency = true; Background = Brushes.Transparent;
        ResizeMode = ResizeMode.NoResize; SizeToContent = SizeToContent.Height; Width = 480;
        WindowStartupLocation = owner != null ? WindowStartupLocation.CenterOwner : WindowStartupLocation.CenterScreen;
        ShowInTaskbar = owner == null; Title = title;
        var sp = new StackPanel { Margin = new Thickness(26, 22, 26, 22) };
        sp.Children.Add(Ui.T(title, 18, "Text1", FontWeights.Bold, new Thickness(0, 0, 0, 10)));
        sp.Children.Add(Ui.T(body, 13.5, "Text2"));
        if (mono != null)
            sp.Children.Add(new TextBox
            {
                Text = mono, IsReadOnly = true, FontFamily = new FontFamily("Consolas"), FontSize = 15, Margin = new Thickness(0, 12, 0, 0), TextWrapping = TextWrapping.Wrap,
            });
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0, 20, 0, 0) };
        if (no != null) buttons.Children.Add(Ui.Btn(no, "Ghost", (_, _) => { _result = false; Close(); }, new Thickness(0, 0, 10, 0)));
        var y = Ui.Btn(yes, danger ? "DangerBtn" : "Primary", (_, _) => { _result = true; Close(); });
        y.IsDefault = no == null;
        buttons.Children.Add(y);
        sp.Children.Add(buttons);
        Content = new Border
        {
            CornerRadius = new CornerRadius(20), Background = Ui.WindowBackground(), BorderBrush = Ui.B("Rim"), BorderThickness = new Thickness(1), Child = sp,
            Effect = new DropShadowEffect { BlurRadius = 30, ShadowDepth = 0, Opacity = 0.5 }, Margin = new Thickness(16),
        };
        MouseLeftButtonDown += (_, e) => { if (e.ButtonState == MouseButtonState.Pressed) try { DragMove(); } catch { } };
        KeyDown += (_, e) => { if (e.Key == Key.Escape) { _result = false; Close(); } };
    }

    public static bool Ask(Window? owner, string title, string body, string yes, string no = "취소", bool danger = false) =>
        Show(new Dlg(owner, title, body, yes, no, danger, null));
    public static void Info(Window? owner, string title, string body, string? mono = null) => Show(new Dlg(owner, title, body, "확인", null, false, mono));

    static bool Show(Dlg d) { d.ShowDialog(); return d._result; }
}
