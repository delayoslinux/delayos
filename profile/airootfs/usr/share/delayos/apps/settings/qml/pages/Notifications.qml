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
    // a switch that could not be written says so and shows the real value again (was: always taken as done)
    function saved(r) { if (!r || r.ok !== true) { win.toast(qsTr("알림 설정을 바꾸지 못했습니다"), "g:cross"); refresh() } }
    function refresh() { win.call("sb.system.notifications", [], function(r) { if (r && !r.error) pg.n = r }); loadApps() }
    property var apps: []
    property bool appsRead: false
    function loadApps() { win.call("sb.system.notify_apps", [], function(r) { if (Array.isArray(r)) { pg.appsRead = true; pg.apps = r } }) }
    // 스위치를 누르면 화면 값부터 바꾸고(바로 보이게), 저장은 뒤에서 해요.
    function put(k, on) { var o = Object.assign({}, pg.n); o[k] = on; pg.n = o }

    SRow {
        key: "n-dnd"; icon: "notifications-disabled"; title: qsTr("방해 금지"); subtitle: qsTr("알림이 표시되지 않고 제어 센터에만 쌓입니다")
        SToggle { checked: pg.n.dnd; onToggled: (on) => { pg.put("dnd", on); win.call("sb.system.set_dnd", [on], pg.saved) } }
    }
    SRow {
        icon: "dialog-warning"; title: qsTr("방해 금지 중에도 중요한 알림 표시"); subtitle: qsTr("경고나 배터리 부족 같은 알림")
        SToggle { checked: pg.n.popups; onToggled: (on) => { pg.put("popups", on); win.call("sb.system.set_notify", ["popups", on], pg.saved) } }
    }
    SRow {
        icon: "notifications"; title: qsTr("중요도가 낮은 알림 표시"); subtitle: qsTr("음악 재생이나 다운로드 완료 같은 알림도 화면에 띄웁니다")
        SToggle { checked: pg.n.lowPriority; onToggled: (on) => { pg.put("lowPriority", on); win.call("sb.system.set_notify", ["lowPriority", on], pg.saved) } }
    }
    SRow {
        icon: "audio-volume-high"; title: qsTr("알림 소리")
        SToggle { checked: pg.n.sounds; onToggled: (on) => { pg.put("sounds", on); win.call("sb.system.set_notify", ["sounds", on], pg.saved) } }
    }
    SRow {
        icon: "emblem-important"; title: qsTr("독에 읽지 않은 알림 수 표시")
        SToggle { checked: pg.n.badges; onToggled: (on) => { pg.put("badges", on); win.call("sb.system.set_notify", ["badges", on], pg.saved) } }
    }
    SHeader { text: qsTr("앱 및 다른 보낸 사람의 알림"); property string key: "n-apps"; function highlight() {} }
    // every app that sends notifications, one switch each (plasmanotifyrc [Applications][<app>]); the list is read
    // when the page shows
    SText { visible: pg.appsRead && !pg.apps.length; text: qsTr("알림을 보내는 앱이 아직 없습니다."); role: "sub"; Layout.bottomMargin: 4 }
    SListIn { repeater: napRep }
    Repeater {
        id: napRep
        model: pg.apps
        SRow {
            appIcon: modelData.icon; icon: modelData.icon ? "" : "notifications"
            title: modelData.name
            subtitle: modelData.on ? "" : qsTr("꺼짐 · 이 앱의 알림은 표시되지도, 기록에 남지도 않습니다")
            SToggle { checked: modelData.on
                onToggled: (on) => win.call("sb.system.set_app_notify", [modelData.id, "on", on], function(r) { if (!r || r.ok !== true) win.toast(qsTr("알림 설정을 바꾸지 못했습니다"), "g:cross"); pg.loadApps() }) }
        }
    }
    // the sounds and popups of the system parts' events (battery low, device plugged in ...): notifyevents page
    SRow { icon: "configure"; title: qsTr("시스템 이벤트 알림"); subtitle: qsTr("배터리 부족, 장치 연결 같은 시스템 알림의 소리와 동작"); chevron: true; onClicked: pg.navigate("notifyevents") }
}
