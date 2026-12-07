// 하는 일: 모니터를 꽂거나 뽑으면 delay-display-defaults.service 를 시작해요 (새 모니터에 기본 해상도/주사율 주기).
// 부르는 곳: KWin 스크립트예요 (etc/xdg/kwinrc 에서 켜요).
// DelayOS display defaults (KWin script, GPL-3.0-or-later). KWin emits screensChanged when a display is connected
// or removed; the user unit delay-display-defaults.service then gives a display DelayOS has not seen its native
// resolution at the highest refresh rate and VRR "Automatic" (/usr/lib/delayos/delay-display-defaults). Nothing
// runs in between: no timer, no polling. The unit is a oneshot, so a burst of signals runs it at most a few times,
// and each run is a no-op once a display is recorded. Asynchronous D-Bus call: KWin never waits for it.
"use strict";

workspace.screensChanged.connect(function () {
    callDBus("org.freedesktop.systemd1", "/org/freedesktop/systemd1", "org.freedesktop.systemd1.Manager",
             "StartUnit", "delay-display-defaults.service", "replace");
});
