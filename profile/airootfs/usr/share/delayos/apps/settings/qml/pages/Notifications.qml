// 하는 일: 알림 페이지예요. 방해 금지, 알림 소리, 중요도가 낮은 알림 같은 스위치를 보여 주고 바꿔요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 file: "Notifications"를 보고 pages/Notifications.qml을 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// 시스템 › 알림 (plasmanotifyrc)
SPage {
    id: pg
    property var n: ({ dnd: false, popups: true, sounds: true, lowPriority: true, badges: true, apps: [] })
    function refresh() { win.call("sb.system.notifications", [], function(r) { if (r && !r.error) pg.n = r }) }
    // 스위치를 누르면 화면 값부터 바꾸고(바로 보이게), 저장은 뒤에서 해요.
    function put(k, on) { var o = Object.assign({}, pg.n); o[k] = on; pg.n = o }

    SRow {
        key: "n-dnd"; icon: "notifications-disabled"; title: qsTr("방해 금지"); subtitle: qsTr("알림이 표시되지 않고 제어 센터에만 쌓입니다")
        SToggle { checked: pg.n.dnd; onToggled: (on) => { pg.put("dnd", on); win.call("sb.system.set_dnd", [on]) } }
    }
    SRow {
        icon: "dialog-warning"; title: qsTr("방해 금지 중에도 중요한 알림 표시"); subtitle: qsTr("경고나 배터리 부족 같은 알림")
        SToggle { checked: pg.n.popups; onToggled: (on) => { pg.put("popups", on); win.call("sb.system.set_notify", ["popups", on]) } }
    }
    SRow {
        icon: "notifications"; title: qsTr("중요도가 낮은 알림 표시"); subtitle: qsTr("음악 재생이나 다운로드 완료 같은 알림도 화면에 띄웁니다")
        SToggle { checked: pg.n.lowPriority; onToggled: (on) => { pg.put("lowPriority", on); win.call("sb.system.set_notify", ["lowPriority", on]) } }
    }
    SRow {
        icon: "audio-volume-high"; title: qsTr("알림 소리")
        SToggle { checked: pg.n.sounds; onToggled: (on) => { pg.put("sounds", on); win.call("sb.system.set_notify", ["sounds", on]) } }
    }
    SRow {
        icon: "emblem-important"; title: qsTr("독에 읽지 않은 알림 수 표시")
        SToggle { checked: pg.n.badges; onToggled: (on) => { pg.put("badges", on); win.call("sb.system.set_notify", ["badges", on]) } }
    }
    SHeader { text: qsTr("앱 및 다른 보낸 사람의 알림") }
    SRow { icon: "notifications"; title: qsTr("앱별 알림 설정"); subtitle: qsTr("앱마다 알림을 켜거나 끄고 소리를 바꿉니다"); chevron: true; onClicked: sys.detach(["kcmshell6", "kcm_notifications"]) }
}
