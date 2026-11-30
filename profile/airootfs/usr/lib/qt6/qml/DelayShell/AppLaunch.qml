pragma Singleton
import QtQuick
import org.kde.plasma.private.kicker as Kicker
import org.kde.plasma.plasma5support as P5Support

// Starts a DelayOS app (or its KDE fallback, Metrics.apps) from inside plasmashell:
//   AppLaunch.launch("taskmanager")
// The start goes through KIO in this process, exactly like a click on the dock or in Start (systemd app
// unit, startup feedback, activation token). The menus used to run `delay-shell launch <app>`: a Python
// helper that started `kioclient exec`, a Qt program, which then asked KIO; two program starts before the
// app itself. Keys that are not in Metrics.apps, or a launch that fails, still go that way.
QtObject {
    id: al
    property Kicker.SimpleFavoritesModel _model: Kicker.SimpleFavoritesModel {}
    property P5Support.DataSource _fallback: P5Support.DataSource {
        engine: "executable"
        connectedSources: []
        onNewData: (source) => disconnectSource(source)
    }
    function launch(key) {
        const cands = Metrics.apps[key]
        if (cands) {
            _model.favorites = cands          // the model keeps the installed ones, in this order
            if (_model.count > 0 && _model.trigger(0, "", null))
                return true
        }
        _fallback.connectSource("setsid -f delay-shell launch " + key)
        return false
    }
}
