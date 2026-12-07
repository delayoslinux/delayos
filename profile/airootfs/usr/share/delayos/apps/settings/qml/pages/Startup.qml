// 하는 일: 시작 프로그램 페이지예요. 로그인할 때 자동으로 켜지는 앱을 보여 주고 켜거나 꺼요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 file: "Startup"을 보고 pages/Startup.qml을 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// 앱 › 시작 프로그램 (~/.config/autostart overrides of /etc/xdg/autostart)
SPage {
    id: pg
    property var items: []
    function refresh() { win.call("pkgs.startup", [], function(r) { if (Array.isArray(r)) pg.items = r }) }

    SText { text: qsTr("로그인할 때 자동으로 시작되는 앱입니다. 끄면 PC가 더 빨리 시작됩니다."); role: "sub"; font.pixelSize: 13; Layout.bottomMargin: 8; wrapMode: Text.Wrap; Layout.fillWidth: true }
    SListIn { repeater: startRep }
    Repeater {
        id: startRep
        model: pg.items
        SRow {
            appIcon: modelData.icon || "application-x-executable"
            title: modelData.name; subtitle: modelData.comment
            SToggle { checked: modelData.enabled; onToggled: (on) => win.call("pkgs.set_startup", [modelData.file, on]) }
        }
    }
    SRow { icon: "list-add"; title: qsTr("앱 또는 스크립트 추가"); chevron: true; onClicked: sys.detach(["kcmshell6", "kcm_autostart"]) }
}
