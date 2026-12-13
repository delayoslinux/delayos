// 하는 일: 작업 표시줄 고정 앱이 옛 기본값 그대로일 때만 새 기본값(브라우저, 파일 탐색기, 작업 관리자)으로 바꿔요.
// 부르는 곳: Plasma 가 사용자마다 다음 로그인 때 한 번만 실행해요 (updates 폴더의 스크립트).
// DelayOS round 17: the taskbar starts with the browser, File Explorer and Task Manager, as on Windows 11;
// Notepad, Calculator and Settings moved to Start's pinned grid. Runs once per user at the next login and
// changes only pin lists that are still exactly our old default (any pin the user added, removed or moved
// keeps the whole list as it is).
var OLD = ["applications:org.delayos.Files.desktop", "applications:org.delayos.Notepad.desktop",
           "applications:org.delayos.Calculator.desktop", "applications:org.delayos.TaskManager.desktop",
           "applications:org.delayos.Settings.desktop"];
var NEW = ["applications:org.delayos.Files.desktop", "applications:org.delayos.TaskManager.desktop"];
var BROWSERS = ["", "applications:google-chrome.desktop", "applications:firefox.desktop"];
function list(v) {
    if (v === undefined || v === null) return [];
    if (typeof v === "object" && v.length !== undefined) return Array.prototype.slice.call(v).map(String);
    var s = String(v);
    return s.length ? s.split(",") : [];
}
// the new list for an old default, null for anything else
function migrated(v) {
    var l = list(v).join(",");
    for (var i = 0; i < BROWSERS.length; i++) {
        var b = BROWSERS[i] ? [BROWSERS[i]] : [];
        if (l === b.concat(OLD).join(",")) return b.concat(NEW);
    }
    return null;
}
panels().forEach(function (p) {
    p.widgets("org.delayos.dock").forEach(function (w) {
        w.currentConfigGroup = ["General"];
        ["launchers"].forEach(function (k) {
            var n = migrated(w.readConfig(k));
            if (n) w.writeConfig(k, n);
        });
        w.reloadConfig();
    });
});
// the copy delay-shell-layout keeps for a dock <-> taskbar switch
try {
    var c = ConfigFile("delayosrc", "Dock");
    var n = migrated(c.readEntry("launchers"));
    if (n) c.writeEntry("launchers", n.join(","));
} catch (e) {}
