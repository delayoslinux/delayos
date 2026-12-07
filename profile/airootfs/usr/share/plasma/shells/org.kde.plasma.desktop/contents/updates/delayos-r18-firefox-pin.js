// 하는 일: 고정 앱이 17차 기본값 그대로일 때만 스토어(그리고 설치돼 있으면 Firefox)를 더해요.
// 부르는 곳: Plasma 가 사용자마다 다음 로그인 때 한 번만 실행해요 (updates 폴더의 스크립트).
// DelayOS round 18: the Store is pinned next to File Explorer and Task Manager (new installations: layout templates,
// browser first when one is installed, Store last).
// A taskbar that still has exactly a default of round 17 gets the same pins as a new installation:
//   File Explorer, Task Manager                  -> [Firefox,] File Explorer, Task Manager, Store
//   <browser>, File Explorer, Task Manager       -> <browser>, File Explorer, Task Manager, Store
// (Firefox only when it is installed.) Runs once per user at the next login; any pin the user added, removed or
// moved keeps the whole list as it is.
var BARE = ["applications:org.delayos.Files.desktop", "applications:org.delayos.TaskManager.desktop"];
var FIREFOX = "applications:firefox.desktop";
var CHROME = "applications:google-chrome.desktop";
var STORE = "applications:org.delayos.Store.desktop";
function list(v) {
    if (v === undefined || v === null) return [];
    if (typeof v === "object" && v.length !== undefined) return Array.prototype.slice.call(v).map(String);
    var s = String(v);
    return s.length ? s.split(",") : [];
}
var haveFirefox = false, haveStore = true;
try { haveFirefox = applicationExists("firefox.desktop") || applicationExists("firefox"); } catch (e) {}
try { haveStore = applicationExists("org.delayos.Store.desktop"); } catch (e) {}
// the new list for a default of round 17, null for anything else
function migrated(v) {
    var l = list(v), s = l.join(","), out = null;
    if (s === BARE.join(",")) out = (haveFirefox ? [FIREFOX] : []).concat(BARE);
    else if (s === [FIREFOX].concat(BARE).join(",") || s === [CHROME].concat(BARE).join(",")) out = l.slice();
    if (!out) return null;
    if (haveStore) out.push(STORE);
    return out.join(",") === s ? null : out;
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
