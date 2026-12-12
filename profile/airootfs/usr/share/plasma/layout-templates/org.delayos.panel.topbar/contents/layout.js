// 하는 일: 위쪽 상단 바 패널을 만들고 상단 바, 팝업 위젯들, 트레이, 상태 영역을 넣는 Plasma 배치 스크립트예요.
// 부르는 곳: usr/local/bin/delay-shell-layout 과 look-and-feel/org.delayos.dock 의 배치 스크립트가 loadTemplate() 로 불러요.
// DelayOS top bar (ui-spec 3.1): full width, 28 px, glass, no margin.
//  [logo | app name ............] [tray icons] [게이밍] [status cluster + date/time]
// plus the zero-width DelayOS popups (Start, command bar, Control Center, calendar, clipboard, Win+X, All apps).
var known = knownWidgetTypes;
function has(id) { return known.indexOf(id) >= 0; }

// every screen gets its own copy (12-12: a second monitor had no dock/bar); screen 0 = the primary one
for (var scr = 0; scr < Math.max(1, screenCount); scr++) (function (scr) {
    // already there (delay-shell-layout screens: a monitor plugged in later gets only what it lacks)
    if (panels().some(function (p) { return p.screen === scr && p.widgets("org.delayos.topbar").length > 0; })) return;
    var top = new Panel("org.kde.panel");
    top.screen = scr;
    top.location = "top";
    top.height = 28;
    top.floating = false;
    top.lengthMode = "fill";
    top.hiding = "none";
    try { top.opacity = "translucent"; } catch (e) {}

    top.addWidget("org.delayos.topbar");

    // DelayOS popups (shell-popups stream): headless plasmoids that draw their own glass windows.
    // Meta alone opens Start (it provides org.kde.plasma.launchermenu). The panel still gives each of
    // them a small slot, so they sit right after the filling left applet, in the empty middle of the bar.
    // 팝업 위젯은 화면에 안 보이지만 패널에 들어 있어야 살아 있어요. 여기서 빼면 그 팝업과 단축키가 사라져요
    var popups = { "org.delayos.start": "", "org.delayos.commandbar": "Meta+S", "org.delayos.controlcenter": "Meta+A",
                   "org.delayos.calendar": "", "org.delayos.clipboard": "Meta+V", "org.delayos.winx": "Meta+X",
                   "org.delayos.allapps": "" };
    if (scr === 0) for (var pid in popups) {   // the popups (and their shortcuts) once, on the first screen
        if (!has(pid)) continue;
        var pw = top.addWidget(pid);
        if (popups[pid]) pw.globalShortcut = popups[pid];
    }

    // StatusNotifier icons only (Steam etc.); every Plasma tray applet is replaced by DelayOS ones
    var tray = top.addWidget("org.kde.plasma.systemtray");
    // Plasma 6: the tray keeps its own item list in its [General] group
    tray.currentConfigGroup = ["General"];
    tray.writeConfig("knownItems", known);     // never auto-add a tray plasmoid later
    tray.writeConfig("extraItems", []);        // load none of them (DelayOS has its own status area)
    tray.writeConfig("showAllItems", true);    // no expander arrow
    tray.reloadConfig();
    var status = top.addWidget("org.delayos.status");
    status.currentConfigGroup = ["General"];
    status.writeConfig("mode", "topbar");
})(scr);
