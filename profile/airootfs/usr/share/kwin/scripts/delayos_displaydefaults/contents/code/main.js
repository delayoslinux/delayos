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
