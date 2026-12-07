// 하는 일: DelayOS 앱(없으면 KDE 대체 앱)을 plasmashell 안에서 바로 실행해요. 예: AppLaunch.launch("settings")
// 부르는 곳: 싱글턴(DelayShell/qmldir). 제어 센터(ControlCenter.qml), Win+X 메뉴(winx/main.qml), 독(dock/main.qml), BarContextArea.qml.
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
    // 주의(성능): 이걸 바꾸면 느려져요 — 이 프로세스 안에서 KIO 로 바로 실행해요. delay-shell launch 로 돌리면 프로그램이 두 개 더 떠요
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
