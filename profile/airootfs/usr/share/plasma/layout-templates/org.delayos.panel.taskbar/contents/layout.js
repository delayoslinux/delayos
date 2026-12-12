// 하는 일: 아래쪽 작업 표시줄 패널 하나를 만들고 독, 팝업 위젯들, 트레이, 상태 영역을 넣는 Plasma 배치 스크립트예요.
// 부르는 곳: usr/local/bin/delay-shell-layout 과 look-and-feel/org.delayos.taskbar 의 배치 스크립트가 loadTemplate() 로 불러요.
// DelayOS "Taskbar" look (ui-spec 3.4): no top bar, one full-width 43 px glass bar at the bottom.
//  [            Start Search TaskView pinned apps (centred on screen)        ] [tray] [⚡ ☼ wifi vol bat] [clock] [bell]
var known = knownWidgetTypes;
function has(id) { return known.indexOf(id) >= 0; }
// the user's pins survive a dock <-> taskbar switch (delay-shell-layout saves them in ~/.config/delayosrc)
function savedPins() {
    try {
        var c = ConfigFile("delayosrc", "Dock");
        var s = c.readEntry("launchers");
        if (s && String(s).length) return String(s).split(",");
    } catch (e) {}
    return null;
}
function pins() {
    var browser = applicationExists("google-chrome.desktop") || applicationExists("google-chrome")
        ? "applications:google-chrome.desktop"
        : (applicationExists("firefox.desktop") || applicationExists("firefox") ? "applications:firefox.desktop" : "");
    // like Windows 11: browser, File Explorer, Task Manager, Store (round 18: the Store pinned too). Notepad,
    // Calculator and Settings are in Start's pinned grid instead.
    var l = ["applications:org.delayos.Files.desktop", "applications:org.delayos.TaskManager.desktop",
             "applications:org.delayos.Store.desktop"];
    if (browser) l.unshift(browser);   // the browser sits first, left of Files
    return l;
}

// every screen gets its own copy (12-12: a second monitor had no dock/bar); screen 0 = the primary one
for (var scr = 0; scr < Math.max(1, screenCount); scr++) (function (scr) {
    // already there (delay-shell-layout screens: a monitor plugged in later gets only what it lacks)
    if (panels().some(function (p) { return p.screen === scr && p.widgets("org.delayos.dock").length > 0; })) return;
    var bar = new Panel("org.kde.panel");
    bar.screen = scr;
    bar.location = "bottom";
    bar.height = 43;
    bar.floating = false;
    bar.lengthMode = "fill";
    bar.hiding = "none";
    try { bar.opacity = "translucent"; } catch (e) {}

    var dock = bar.addWidget("org.delayos.dock");
    dock.currentConfigGroup = ["General"];
    dock.writeConfig("mode", "taskbar");
    dock.writeConfig("launchers", savedPins() || pins());
    // bar menu options chosen in the other layout (delay-shell-layout saves them next to the pins)
    try {
        var saved = ConfigFile("delayosrc", "Dock");
        ["showTaskView", "searchMode", "locked"].forEach(function (k) {
            var v = saved.readEntry(k);
            if (v !== undefined && v !== null && String(v).length) dock.writeConfig(k, String(v));
        });
    } catch (e) {}

    // DelayOS popups (shell-popups stream): headless plasmoids that draw their own glass windows.
    // Meta alone opens Start (it provides org.kde.plasma.launchermenu). The panel still gives each of
    // them a small slot, so they sit right after the filling left applet, in the empty middle of the bar.
    // 팝업 위젯은 화면에 안 보이지만 패널에 들어 있어야 살아 있어요. 여기서 빼면 그 팝업과 단축키가 사라져요
    var popups = { "org.delayos.start": "", "org.delayos.commandbar": "Meta+S", "org.delayos.controlcenter": "Meta+A",
                   "org.delayos.calendar": "", "org.delayos.clipboard": "Meta+V", "org.delayos.winx": "Meta+X",
                   "org.delayos.allapps": "" };
    if (scr === 0) for (var pid in popups) {   // the popups (and their shortcuts) once, on the first screen
        if (!has(pid)) continue;
        var pw = bar.addWidget(pid);
        if (popups[pid]) pw.globalShortcut = popups[pid];
    }

    // right end, left -> right (user, 12-12): [volume battery] [tray icons, fcitx5 한/A last] [network clock bell]
    var statusL = bar.addWidget("org.delayos.status");
    statusL.currentConfigGroup = ["General"];
    statusL.writeConfig("mode", "taskbar");
    statusL.writeConfig("part", "left");      // volume + battery, left of the tray
    var tray = bar.addWidget("org.kde.plasma.systemtray");
    // Plasma 6: the tray keeps its own item list in its [General] group
    tray.currentConfigGroup = ["General"];
    tray.writeConfig("knownItems", known);     // never auto-add a tray plasmoid later
    tray.writeConfig("extraItems", []);        // load none of them (DelayOS has its own status area)
    tray.writeConfig("showAllItems", true);    // no expander arrow
    tray.reloadConfig();
    var status = bar.addWidget("org.delayos.status");
    status.currentConfigGroup = ["General"];
    status.writeConfig("mode", "taskbar");
    status.writeConfig("part", "right");     // network, clock, bell: right of the tray
})(scr);
