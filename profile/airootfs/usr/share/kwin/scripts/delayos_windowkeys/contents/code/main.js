// 하는 일: Windows 11 식 창 단축키를 더해요 (Win+↓, Win+M, Win+Shift+M, Win+Home, Win+Ctrl+D, Win+Ctrl+F4).
// 부르는 곳: KWin 스크립트예요 (etc/xdg/kwinrc 에서 켜요. 단축키 값은 etc/skel/.config/kglobalshortcutsrc 와
//           etc/xdg/plasma-workspace/env/delay-windowkeys.sh 가 맞춰요).
// DelayOS window keys (KWin script, GPL-3.0-or-later): the Windows 11 window and desktop keys KWin has no
// action of its own for. Nothing runs except when one of the keys is pressed.
//   Meta+Down        a full-screen, maximised or snapped (quick-tiled) window is restored first; a restored
//                    window is minimised. KWin's own "Window Minimize" keeps Meta+PgDown (delay-windowkeys.sh
//                    moves Meta+Down away from it once per user).
//   Meta+M           minimise every window of the current desktop      Meta+Shift+M  bring those back
//   Meta+Home        minimise every window except the active one
//   Meta+Ctrl+D      add a virtual desktop and switch to it               Meta+Ctrl+F4  close the current one
"use strict";

function onCurrentDesktop(w) {
    if (w.onAllDesktops) return true;
    const cur = workspace.currentDesktop;
    return !!cur && w.desktops.some(function (d) { return d.id === cur.id; });
}
// ordinary app windows of the current desktop (no panels, popups, the desktop itself)
function appWindows() {
    return workspace.windowList().filter(function (w) {
        return w.normalWindow && !w.skipTaskbar && onCurrentDesktop(w);
    });
}

registerShortcut("DelayOS Restore or Minimize", "창 복원 또는 최소화 (Windows처럼)", "Meta+Down", function () {
    const w = workspace.activeWindow;
    if (!w || !w.normalWindow) return;
    if (w.fullScreen) { w.fullScreen = false; return; }
    if (w.maximizeMode !== 0) { w.setMaximize(false, false); return; }
    if (w.tile) { w.tile = null; return; }
    if (w.minimizable) w.minimized = true;
});

// Win+M / Win+Shift+M: only the windows Win+M put away come back, in their old order
let minimizedByKey = [];
registerShortcut("DelayOS Minimize All", "모든 창 최소화", "Meta+M", function () {
    minimizedByKey = [];
    appWindows().forEach(function (w) {
        if (!w.minimized && w.minimizable) { w.minimized = true; minimizedByKey.push(w); }
    });
});
registerShortcut("DelayOS Restore Minimized", "최소화한 창 복원", "Meta+Shift+M", function () {
    const list = minimizedByKey;
    minimizedByKey = [];
    list.forEach(function (w) {
        try { if (w.minimized) w.minimized = false; } catch (e) {}   // the window may be gone
    });
    if (list.length) {
        try { workspace.activeWindow = list[list.length - 1]; } catch (e) {}
    }
});

registerShortcut("DelayOS Minimize Others", "다른 창 모두 최소화", "Meta+Home", function () {
    const active = workspace.activeWindow;
    appWindows().forEach(function (w) {
        if (w !== active && !w.minimized && w.minimizable) w.minimized = true;
    });
});

registerShortcut("DelayOS New Desktop", "새 데스크톱 추가", "Meta+Ctrl+D", function () {
    if (typeof workspace.createDesktop !== "function") return;
    const n = workspace.desktops.length;
    workspace.createDesktop(n, "");          // empty name: KWin names it ("데스크톱 5")
    const all = workspace.desktops;
    if (all.length > n) workspace.currentDesktop = all[all.length - 1];
});

registerShortcut("DelayOS Close Desktop", "현재 데스크톱 닫기", "Meta+Ctrl+F4", function () {
    if (typeof workspace.removeDesktop !== "function") return;
    const all = workspace.desktops;
    const cur = workspace.currentDesktop;
    if (all.length <= 1 || !cur) return;     // the last desktop stays
    // KWin moves the windows of a removed desktop to a neighbouring one; switch there first, as Windows does
    let i = 0;
    for (; i < all.length; i++) if (all[i].id === cur.id) break;
    workspace.currentDesktop = all[i > 0 ? i - 1 : 1];
    workspace.removeDesktop(cur);
});
