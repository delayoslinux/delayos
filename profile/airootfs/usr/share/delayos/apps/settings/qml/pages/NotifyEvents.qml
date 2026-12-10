// 하는 일: 시스템 이벤트 알림 페이지예요. 배터리 부족, 장치 연결 같은 알림을 보내는 시스템 부분과 앱을 보여 주고,
// 펼치면 이벤트마다 팝업 표시와 소리 재생을 켜고 꺼요. (12-11: KDE의 kcm_notifications 창 대신)
// 부르는 곳: 알림 페이지의 "시스템 이벤트 알림" (registry.js의 notifyevents).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

SPage {
    id: pg
    property var apps: []
    property bool loaded: false
    property var evs: ({})          // app id -> events (read when its card is opened)
    function refresh() {
        win.call("sb.notifyevents.apps", [], function(r) { if (Array.isArray(r)) { pg.loaded = true; pg.apps = r } })
        // cards already open show fresh state again
        for (var k in pg.evs) loadEvents(k)
    }
    function loadEvents(app) {
        win.call("sb.notifyevents.events", [app], function(r) {
            if (!Array.isArray(r)) return
            var o = Object.assign({}, pg.evs); o[app] = r; pg.evs = o
        })
    }
    function setEv(sw, app, ev, kind, on) {
        win.call("sb.notifyevents.set_event", [app, ev, kind, on], function(r) {
            if (!r || r.ok !== true) {
                sw.sync()
                win.toast(r && r.error === "noSound" ? qsTr("이 이벤트에는 소리 파일이 없습니다") : qsTr("알림 설정을 바꾸지 못했습니다"), "g:cross")
            }
            pg.loadEvents(app)
        })
    }
    function resetApp(app) {
        win.call("sb.notifyevents.reset", [app], function(r) {
            if (r && r.ok) win.toast(qsTr("기본값으로 되돌렸습니다")); else win.toast(qsTr("기본값으로 되돌리지 못했습니다"), "g:cross")
            pg.loadEvents(app)
        })
    }

    SText { visible: !pg.loaded; text: qsTr("목록을 불러오는 중…"); role: "sub"; Layout.bottomMargin: 4 }
    SText { visible: pg.loaded && !pg.apps.length; text: qsTr("시스템 이벤트 알림을 보내는 앱이 없습니다."); role: "sub"; Layout.bottomMargin: 4 }
    SListIn { repeater: appRep }
    Repeater {
        id: appRep
        model: pg.apps
        SExpander {
            id: card
            required property var modelData
            expanded: false
            icon: modelData.icon || "notifications"
            title: modelData.name
            subtitle: modelData.comment ? modelData.comment : qsTr("이벤트 %1개").arg(modelData.count)
            onExpandedChanged: if (expanded) pg.loadEvents(modelData.id)
            readonly property var list: expanded ? (pg.evs[modelData.id] || []) : []
            SText { visible: card.expanded && !pg.evs[card.modelData.id]; text: qsTr("불러오는 중…"); role: "sub" }
            Repeater {
                model: card.list
                SRow {
                    required property var modelData
                    flat: true
                    title: modelData.name
                    subtitle: [modelData.comment, modelData.hasSound ? qsTr("소리: %1").arg(modelData.soundFile) : ""].filter(function(x) { return x }).join("  ·  ")
                    Row {
                        spacing: 18
                        Row {
                            spacing: 8
                            SText { text: qsTr("팝업 표시"); role: "sub"; anchors.verticalCenter: parent.verticalCenter }
                            SToggle { id: popSw; showLabel: false; checked: modelData.popup
                                onToggled: (on) => pg.setEv(popSw, card.modelData.id, modelData.id, "popup", on) }
                        }
                        Row {
                            spacing: 8
                            SText { text: qsTr("소리 재생"); role: "sub"; anchors.verticalCenter: parent.verticalCenter }
                            SToggle { id: sndSw; showLabel: false; checked: modelData.sound; enabled: modelData.hasSound
                                onToggled: (on) => pg.setEv(sndSw, card.modelData.id, modelData.id, "sound", on) }
                        }
                    }
                }
            }
            SButton {
                visible: card.list.some(function(e) { return e.changed })
                text: qsTr("기본값으로 되돌리기")
                onClicked: pg.resetApp(card.modelData.id)
            }
        }
    }
}
