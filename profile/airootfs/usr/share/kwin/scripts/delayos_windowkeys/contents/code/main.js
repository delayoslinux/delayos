// DelayOS window keys (KWin script, GPL-3.0-or-later).
// Meta+Down as on Windows: a full-screen, maximised or snapped (quick-tiled) window is restored first; a
// restored window is minimised. KWin's own "Window Minimize" keeps Meta+PgDown (delay-windowkeys.sh moves
// Meta+Down away from it once per user). Nothing runs except when the key is pressed.
"use strict";
registerShortcut("DelayOS Restore or Minimize", "창 복원 또는 최소화 (Windows처럼)", "Meta+Down", function () {
    const w = workspace.activeWindow;
    if (!w || !w.normalWindow) return;
    if (w.fullScreen) { w.fullScreen = false; return; }
    if (w.maximizeMode !== 0) { w.setMaximize(false, false); return; }
    if (w.tile) { w.tile = null; return; }
    if (w.minimizable) w.minimized = true;
});
