// 하는 일: 아래쪽에 떠 있는 독 패널을 만들고 독 위젯(고정 앱 포함)을 넣는 Plasma 배치 스크립트예요.
// 부르는 곳: usr/local/bin/delay-shell-layout 과 look-and-feel/org.delayos.dock 의 배치 스크립트가 loadTemplate() 로 불러요.
// DelayOS floating dock (ui-spec 3.2): centred, fit to content (456 x 47 with 9 items),
// 17 px above the bottom edge, radius 14, glass. It never reserves space and never
// "unfloats": windows go below it (maximised windows reach the bottom edge under it).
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
    var dockPanel = new Panel("org.kde.panel");
    dockPanel.screen = scr;
    dockPanel.location = "bottom";
    dockPanel.height = 47;
    dockPanel.floating = true;
    dockPanel.lengthMode = "fit";
    dockPanel.alignment = "center";
    dockPanel.hiding = "none";   // reserves its height: maximized windows end above it (final ISO test 3)
    try { dockPanel.opacity = "translucent"; } catch (e) {}

    var dock = dockPanel.addWidget("org.delayos.dock");
    dock.currentConfigGroup = ["General"];
    dock.writeConfig("mode", "dock");
    dock.writeConfig("launchers", savedPins() || pins());
    // bar menu options chosen in the other layout (delay-shell-layout saves them next to the pins)
    try {
        var saved = ConfigFile("delayosrc", "Dock");
        ["showTaskView", "searchMode", "locked"].forEach(function (k) {
            var v = saved.readEntry(k);
            if (v !== undefined && v !== null && String(v).length) dock.writeConfig(k, String(v));
        });
    } catch (e) {}
    // The Start popup (org.delayos.start) lives in the top bar with the other DelayOS popups.
})(scr);
