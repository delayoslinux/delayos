/*
    DelayOS launch zoom (KWin scripted effect, GPL-3.0-or-later).

    A window that opens while the pointer is on the dock (the click that started it) grows out of the
    pointer, that is out of the dock icon: scale 0.2 -> 1, moved from the icon to its place, opacity 0.5 -> 1.
    Only scale, translation and opacity of the window's own texture are animated (no relayout, no extra
    rendering of the client); the window is drawn at its final size from its first frame.
    Every other window keeps KWin's own open animation (the "scale" effect): this effect takes the open
    grab only for the windows it animates, and "scale" steps back for those (it watches the grab role).
    Duration: Duration (default 800) x KDE's animation speed (animationTime): 200 ms at the DelayOS speed
    0.25, 120 ms on the low tier, nothing at all when animations are off (potato, 게이밍, 최소).
*/
// 하는 일: 독에서 앱을 누르면 새 창이 그 아이콘에서 커지면서 나오는 KWin 효과예요.
// 부르는 곳: KWin 이 불러요 (etc/xdg/kwinrc 에서 켜요. delay-perfmode 와 potato 단계의 kwinrc 가 끄기도 해요).
"use strict";

class LaunchZoom {
    constructor() {
        effect.configChanged.connect(this.loadConfig.bind(this));
        effects.windowAdded.connect(this.windowAdded.bind(this));
        effects.windowDataChanged.connect(this.windowDataChanged.bind(this));
        this.loadConfig();
    }

    loadConfig() {
        this.baseDuration = effect.readConfig("Duration", 800);
        this.dockStrip = effect.readConfig("DockStrip", 80);   // px at the bottom edge where the dock lives
    }

    static isAppWindow(w) {
        if (!w.managed || w.popupWindow || w.lockScreen || w.outline || w.transient) return false;
        if (w.windowClass == "plasmashell plasmashell" || w.windowClass == "plasmashell org.kde.plasmashell") return false;
        return w.normalWindow;
    }

    windowAdded(w) {
        // cheapest tests first: every popup, menu and tooltip of the shell also arrives here (each property
        // read is a call into KWin), and those are never normal windows
        // 주의(성능): 이걸 바꾸면 느려져요 — 제일 싼 검사를 먼저 해요. 셸의 팝업, 메뉴, 툴팁도 전부 여기로 들어와요
        if (!w.normalWindow) return;
        // per window, not cached in loadConfig: 게이밍 / 최소 mode change the animation speed (to 0) at run time
        const duration = animationTime(this.baseDuration);
        if (duration <= 0) return;
        if (effects.hasActiveFullScreenEffect || !LaunchZoom.isAppWindow(w) || !w.visible) return;
        if (effect.isGrabbed(w, Effect.WindowAddedGrabRole)) return;
        const c = effects.cursorPos;
        // KWin 6 scripted effects have no effects.clientArea() (TypeError on every app window, so the zoom
        // never ran): the window's output geometry is the same full-screen area
        const scr = w.screen;
        const area = scr && scr.geometry ? scr.geometry : effects.virtualScreenGeometry;
        if (c.y < area.y + area.height - this.dockStrip || c.x < area.x || c.x > area.x + area.width) return;
        const g = w.geometry;
        const dx = c.x - (g.x + g.width / 2), dy = c.y - (g.y + g.height / 2);
        if (!effect.grab(w, Effect.WindowAddedGrabRole)) return;
        w.launchZoom = animate({
            window: w,
            curve: QEasingCurve.OutCubic,
            duration: duration,
            animations: [
                { type: Effect.Scale, from: 0.2, to: 1.0 },
                { type: Effect.Translation, from: { value1: dx, value2: dy }, to: { value1: 0, value2: 0 } },
                { type: Effect.Opacity, from: 0.5, to: 1.0 }
            ]
        });
    }

    windowDataChanged(w, role) {
        // another effect took the window over: let it
        if (role == Effect.WindowAddedGrabRole && w.launchZoom && !effect.isGrabbed(w, role)) {
            cancel(w.launchZoom);
            delete w.launchZoom;
        }
    }
}

new LaunchZoom();
