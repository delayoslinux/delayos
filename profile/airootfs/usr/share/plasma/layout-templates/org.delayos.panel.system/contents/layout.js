// 하는 일: 독 배치(기본)의 오른쪽 끝 "시스템 묶음" 패널을 만들어요. 트레이(입력기 한/A 포함), 상태 영역
//          (네트워크, 소리, 배터리 …), 두 줄 시계가 들어가고, 화면에 안 보이는 팝업 위젯들도 여기에 살아요.
//          모양은 독과 같은 떠 있는 DelayOS 패널(같은 높이, 둥글기, 색)이에요.
// 부르는 곳: usr/local/bin/delay-shell-layout split, look-and-feel/org.delayos.split 의 배치 스크립트 (loadTemplate).
//   [ Start Search TaskView apps ]  (centred, org.delayos.panel.dock)            [ tray | status | clock ]
var known = knownWidgetTypes;
function has(id) { return known.indexOf(id) >= 0; }

// every screen gets its own copy (12-12: a second monitor had no dock/bar); screen 0 = the primary one
for (var scr = 0; scr < Math.max(1, screenCount); scr++) (function (scr) {
    // already there (delay-shell-layout screens: a monitor plugged in later gets only what it lacks)
    if (panels().some(function (p) { return p.screen === scr && p.widgets("org.delayos.status").length > 0; })) return;
    var sys = new Panel("org.kde.panel");
    sys.screen = scr;
    sys.location = "bottom";
    sys.height = 47;                 // the dock's height: both groups share one baseline
    sys.floating = true;
    sys.lengthMode = "fit";
    sys.alignment = "right";
    sys.hiding = "none";   // reserves its height like the dock (final ISO test 3)
    try { sys.opacity = "translucent"; } catch (e) {}

    // DelayOS popups (shell-popups stream): headless plasmoids that draw their own glass windows; they must
    // live in a panel or the popup and its shortcut disappear (same list as the taskbar template)
    var popups = { "org.delayos.start": "", "org.delayos.commandbar": "Meta+S", "org.delayos.controlcenter": "Meta+A",
                   "org.delayos.calendar": "", "org.delayos.clipboard": "Meta+V", "org.delayos.winx": "Meta+X",
                   "org.delayos.allapps": "" };
    if (scr === 0) for (var pid in popups) {   // the popups (and their shortcuts) once, on the first screen
        if (!has(pid)) continue;
        var pw = sys.addWidget(pid);
        if (popups[pid]) pw.globalShortcut = popups[pid];
    }

    // right end, left -> right (user, 12-12): [volume battery] [tray icons, fcitx5 한/A last] [network clock bell]
    var statusL = sys.addWidget("org.delayos.status");
    statusL.currentConfigGroup = ["General"];
    statusL.writeConfig("mode", "taskbar");
    statusL.writeConfig("part", "left");      // volume + battery, left of the tray
    var tray = sys.addWidget("org.kde.plasma.systemtray");
    tray.currentConfigGroup = ["General"];
    tray.writeConfig("knownItems", known);     // never auto-add a tray plasmoid later
    tray.writeConfig("extraItems", []);        // StatusNotifier icons only (fcitx5 한/A, apps)
    tray.writeConfig("showAllItems", true);    // no expander arrow
    tray.reloadConfig();
    var status = sys.addWidget("org.delayos.status");
    status.currentConfigGroup = ["General"];
    status.writeConfig("mode", "taskbar");     // tray-side status buttons + the two-line clock
    status.writeConfig("part", "right");     // network, clock, bell: right of the tray
})(scr);
