// 하는 일: 고급 전원 설정 페이지예요. 전원 연결, 배터리 사용, 배터리 부족 세 경우의 화면 어둡게·화면 끄기·절전 시간과
// 배터리 부족 기준을 따로 정해요. (12-10: KDE의 kcm_powerdevilprofilesconfig 창 대신)
// 부르는 곳: 전원 및 배터리 페이지의 "고급 전원 설정" (registry.js의 poweradv).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

SPage {
    id: pg
    property var a: ({ profiles: {}, battery: false })
    readonly property var times: [30, 60, 120, 300, 600, 900, 1800, 3600, 0]
    function tlabel(s) {
        if (s === 0) return qsTr("안 함")
        if (s % 60) return s < 60 ? qsTr("%1초").arg(s) : qsTr("%1분 %2초").arg(Math.floor(s / 60)).arg(s % 60)
        return s < 3600 || s % 3600 ? qsTr("%1분").arg(s / 60) : qsTr("%1시간").arg(s / 3600)
    }
    // a saved time that is not in the list is shown as its own entry
    function tlist(cur) {
        var l = times.filter(function(s) { return s > 0 })
        if (cur > 0 && l.indexOf(cur) < 0) { l.push(cur); l.sort(function(x, y) { return x - y }) }
        return l.concat([0])
    }
    function cur(prof, kind) { var p = pg.a.profiles[prof]; return p ? p[kind] : 0 }
    function load() { win.call("sb.system.power_adv", [], function(r) { if (r && !r.error) pg.a = r }) }
    function refresh() { load() }
    function apply(dd, fn, args) {
        win.call(fn, args, function(r) {
            if (r && !r.error && r.ok === true) { pg.load(); return }
            win.call("sb.system.power_adv", [], function(q) { if (q && !q.error) pg.a = q; dd.sync() })
            win.toast(qsTr("전원 설정을 바꾸지 못했습니다"), "g:cross")
        })
    }
    Component.onCompleted: load()

    // one block per PowerDevil profile; the battery ones only on a PC with a battery
    Repeater {
        model: [
            { prof: "AC", title: qsTr("전원 연결됨"), bat: false },
            { prof: "Battery", title: qsTr("배터리 사용 중"), bat: true },
            { prof: "LowBattery", title: qsTr("배터리 부족"), bat: true }
        ]
        delegate: ColumnLayout {
            id: blk
            required property var modelData
            Layout.fillWidth: true; spacing: 4
            visible: !modelData.bat || !!pg.a.battery
            SHeader { text: modelData.title }
            Repeater {
                model: [
                    { kind: "dim", title: qsTr("다음 시간 후 화면 어둡게"), icon: "g:monitor" },
                    { kind: "screen", title: qsTr("다음 시간 후 화면 끄기"), icon: "g:monitor" },
                    { kind: "sleep", title: qsTr("다음 시간 후 절전 모드로 전환"), icon: "g:moon" }
                ]
                delegate: SRow {
                    required property var modelData
                    readonly property string prof: blk.modelData.prof
                    Layout.fillWidth: true
                    icon: modelData.icon; title: modelData.title
                    SDropdown {
                        id: dd
                        readonly property var vals: pg.tlist(pg.cur(prof, modelData.kind))
                        model: vals.map(function(s) { return pg.tlabel(s) })
                        currentIndex: Math.max(0, vals.indexOf(pg.cur(prof, modelData.kind)))
                        onActivated: (i) => pg.apply(dd, "sb.system.set_power_adv", [prof, modelData.kind, vals[i]])
                    }
                }
            }
        }
    }

    SHeader { visible: !!pg.a.battery; text: qsTr("배터리 부족 기준") }
    SRow {
        visible: !!pg.a.battery; icon: "battery-low"; title: qsTr("배터리 부족으로 볼 잔량")
        subtitle: qsTr("이 아래로 내려가면 '배터리 부족' 설정을 씁니다")
        SDropdown { id: lowDd; readonly property var vals: [5, 10, 15, 20, 25, 30]
            model: vals.map(function(v) { return v + "%" })
            currentIndex: Math.max(0, vals.indexOf(pg.a.lowLevel || 10))
            onActivated: (i) => pg.apply(lowDd, "sb.system.set_battery_level", ["low", vals[i]]) }
    }
    SRow {
        visible: !!pg.a.battery; icon: "battery-caution"; title: qsTr("배터리 위험 잔량")
        SDropdown { id: critDd; readonly property var vals: [2, 3, 5, 7, 10]
            model: vals.map(function(v) { return v + "%" })
            currentIndex: Math.max(0, vals.indexOf(pg.a.criticalLevel || 5))
            onActivated: (i) => pg.apply(critDd, "sb.system.set_battery_level", ["critical", vals[i]]) }
    }
    SRow {
        visible: !!pg.a.battery; icon: "g:power"; title: qsTr("배터리가 위험 잔량이면")
        SDropdown { id: actDd; implicitWidth: 200
            readonly property var vals: [1].concat(pg.a.canHibernate ? [2] : []).concat([8, 0])
            model: vals.map(function(v) { return ({ 0: qsTr("아무것도 안 함"), 1: qsTr("절전"), 2: qsTr("최대 절전"), 8: qsTr("시스템 종료") })[v] })
            currentIndex: Math.max(0, vals.indexOf(pg.a.criticalAction === undefined ? 1 : pg.a.criticalAction))
            onActivated: (i) => pg.apply(actDd, "sb.system.set_battery_level", ["action", vals[i]]) }
    }
}
