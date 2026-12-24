// 하는 일: Windows 11 식 창 단축키를 더해요 (Win+↓, Win+M, Win+Shift+M, Win+Home, Win+Ctrl+D, Win+Ctrl+F4).
// 부르는 곳: KWin 스크립트예요 (etc/xdg/kwinrc 에서 켜요. 단축키 값은 etc/skel/.config/kglobalshortcutsrc 와
//           etc/xdg/plasma-workspace/env/delay-windowkeys.sh 가 맞춰요).
// DelayOS window keys (KWin script, GPL-3.0-or-later): the Windows 11 window and desktop keys KWin has no
// action of its own for. Nothing else runs except when one of the keys is pressed, and once when a window opens:
//   Meta+Down        a full-screen, maximised or snapped (quick-tiled) window is restored first; a restored
//                    window is minimised. KWin's own "Window Minimize" keeps Meta+PgDown (delay-windowkeys.sh
//                    moves Meta+Down away from it once per user).
//   Meta+M           minimise every window of the current desktop      Meta+Shift+M  bring those back
//   Meta+Home        minimise every window except the active one
//   Meta+Ctrl+D      add a virtual desktop and switch to it               Meta+Ctrl+F4  close the current one
//   a new window KWin places partly outside the work area (it reopens where it was last, also where it was
//   snapped: Files snapped right came back at x=640 at its full width, half off screen; global retest M4) is
//   moved back in, centred; one KWin opens in the very corner of the work area (remembered after a maximise)
//   is centred; a second window of the same app on top of the first is moved down and right (cascade)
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

// KWin may expose a layer surface as a normal window. Its anchors already
// place it on the output. Moving it into the work area would centre the
// dock, the status tray or the desktop icons on a screen change.
function placeableApp(w) {
    if (!w || !w.normalWindow || w.skipTaskbar || w.specialWindow || w.dock ||
        w.desktopWindow || w.moveable === false) return false;
    const layer = /^(desktop|delayos-(desktop-icons|bar|bar-edge|system|topbar))$/;
    return !layer.test(w.resourceName) && !layer.test(w.resourceClass);
}

workspace.windowAdded.connect(function (w) {
    if (!placeableApp(w) || w.fullScreen || w.maximizeMode !== 0 || w.tile) return;
    const a = workspace.clientArea(KWin.PlacementArea, w), g = w.frameGeometry;
    const W = Math.min(g.width, a.width), H = Math.min(g.height, a.height);
    const centre = { x: a.x + Math.round((a.width - W) / 2), y: a.y + Math.round((a.height - H) / 2), width: W, height: H };
    if (g.x < a.x || g.y < a.y || g.x + g.width > a.x + a.width || g.y + g.height > a.y + a.height) {
        if (g.width > a.width || g.height > a.height) { fitWindow(w); return; }
        w.frameGeometry = centre; return;
    }
    // KWin's "remember position" rule (etc/xdg/kwinrulesrc) stores the top-left corner of the work area for a
    // window that was maximised and restored before it was closed: it reopened in the corner (K15/G13, final ISO
    // retest 3). A window smaller than the work area that opens exactly in its corner is centred instead.
    if (g.x === a.x && g.y === a.y && (g.width < a.width || g.height < a.height)) { w.frameGeometry = centre; return; }
    // a second window of the same app at the remembered place would cover the first exactly (Win+E twice, G13):
    // it is moved down and right like Windows' cascade, as long as it stays inside the work area
    const same = workspace.windowList().filter(function (o) {
        return o !== w && placeableApp(o) && o.resourceClass === w.resourceClass && o.frameGeometry.x === g.x && o.frameGeometry.y === g.y;
    });
    if (!same.length) return;
    let x = g.x, y = g.y;
    for (let i = 0; i < 8; i++) {
        x += 32; y += 32;
        if (x + g.width > a.x + a.width || y + g.height > a.y + a.height) { x = a.x + 16 * (i + 1); y = a.y + 16 * (i + 1); }
        const taken = workspace.windowList().some(function (o) { return o !== w && placeableApp(o) && o.frameGeometry.x === x && o.frameGeometry.y === y; });
        if (!taken) break;
    }
    if (x + g.width <= a.x + a.width && y + g.height <= a.y + a.height) w.frameGeometry = { x: x, y: y, width: g.width, height: g.height };
});

// a window that no longer fits the work area after the display scale or resolution changed (100 % -> 150 %: Settings
// stayed larger than the screen with its title buttons off screen, G14; Calculator at 150 % reached under the
// dock, K4) is made to fit and centred; one that cannot become that small (its minimum size) is maximised
function fitWindow(w) {
    if (!placeableApp(w) || w.fullScreen || w.maximizeMode !== 0 || w.tile || w.minimized) return;
    const a = workspace.clientArea(KWin.PlacementArea, w), g = w.frameGeometry;
    if (g.x >= a.x && g.y >= a.y && g.x + g.width <= a.x + a.width && g.y + g.height <= a.y + a.height) return;
    const m = w.minSize, fw = g.width - w.clientGeometry.width, fh = g.height - w.clientGeometry.height;
    if (m && (m.width + fw > a.width || m.height + fh > a.height)) { w.setMaximize(true, true); return; }
    const W = Math.min(g.width, a.width), H = Math.min(g.height, a.height);
    w.frameGeometry = { x: a.x + Math.round((a.width - W) / 2), y: a.y + Math.round((a.height - H) / 2), width: W, height: H };
}
function fitAll() { workspace.windowList().forEach(fitWindow); }
workspace.virtualScreenGeometryChanged.connect(fitAll);
workspace.screensChanged.connect(fitAll);
