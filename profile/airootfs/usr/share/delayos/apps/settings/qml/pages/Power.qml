// 하는 일: 전원 및 배터리 페이지예요. 배터리 상태, 전원 모드, 게임 모드, 화면 끄기·절전 시간을 보여 주고 바꿔요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 file: "Power"를 보고 pages/Power.qml을 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// 시스템 › 전원 및 배터리 (delay-perfmode, delay-gamemode + powerdevilrc)
SPage {
    id: pg
    property var p: ({ battery: null })
    readonly property var times: [60, 120, 300, 600, 900, 1800, 3600, 0]
    function tlabel(s) {
        if (s === 0) return qsTr("안 함")
        if (s % 60) return s < 60 ? qsTr("%1초").arg(s) : qsTr("%1분 %2초").arg(Math.floor(s / 60)).arg(s % 60)
        return s < 3600 || s % 3600 ? qsTr("%1분").arg(s / 60) : qsTr("%1시간").arg(s / 3600)
    }
    // the saved timeouts (0: 안 함). A time that is not in the list (set in the KDE module, 45분) is shown as its
    // own entry instead of 10분, which looked as if it were set
    readonly property int screenCur: p.screenOff === 0 ? 0 : (p.screenOff || 600)
    readonly property int sleepCur: p.sleepAction === 0 ? 0 : (p.sleep || 1800)
    // 목록에 없는 시간(KDE 설정에서 고른 값)은 따로 한 줄로 끼워 넣고, '안 함'(0)은 늘 맨 끝에 둬요.
    function tlist(cur) {
        var l = times.filter(function(s) { return s > 0 })
        if (cur > 0 && l.indexOf(cur) < 0) { l.push(cur); l.sort(function(a, b) { return a - b }) }
        l.push(0)
        return l
    }
    function tmodel(l) { return l.map(function(s) { return pg.tlabel(s) + (pg.times.indexOf(s) < 0 ? qsTr(" (사용자 지정)") : "") }) }
    readonly property var screenTimes: tlist(screenCur)
    readonly property var sleepTimes: tlist(sleepCur)
    // power button / lid choices (PowerDevil numbers): 최대 절전 only where it can work, the logout screen only
    // for the button
    readonly property var btnActs: [8, 1].concat(p.canHibernate ? [2] : []).concat([16, 32, 64, 0])
    readonly property var lidActs: [1].concat(p.canHibernate ? [2] : []).concat([32, 64, 8, 0])
    readonly property var limits: [100, 90, 80, 70, 60]
    function actLabel(a) {
        return ({ 0: qsTr("아무것도 안 함"), 1: qsTr("절전"), 2: qsTr("최대 절전"), 8: qsTr("시스템 종료"), 16: qsTr("무엇을 할지 묻기"),
                  32: qsTr("화면 잠금"), 64: qsTr("화면 끄기") })[a] || qsTr("사용자 지정")
    }
    function load() { win.call("sb.system.power", [], function(r) { if (r && !r.error) pg.p = r }) }
    function refresh() { load(); refreshMode() }
    // a value that was not saved goes back to the saved one (fresh read, sync() drops the pick), with a toast
    function apply(dd, fn, args, failText) {
        win.call(fn, args, function(r) {
            if (r && !r.error && r.ok === true) { pg.load(); return }
            win.call("sb.system.power", [], function(q) { if (q && !q.error) pg.p = q; dd.sync() })
            win.toast(failText, "g:cross")
        })
    }

    Rectangle {
        visible: !!pg.p.battery
        Layout.fillWidth: true; Layout.preferredHeight: 84; Layout.bottomMargin: 8
        radius: Theme.rMd; color: Theme.card; border.width: 1; border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.035) : "#E9E9EC"
        RowLayout {
            anchors.fill: parent; anchors.margins: 18; spacing: 16
            SIcon { name: "battery-full"; size: 36; tint: Theme.text1 }
            ColumnLayout { spacing: 2
                SText { text: pg.p.battery ? pg.p.battery.percent + "%" : ""; font.pixelSize: 24; font.weight: Font.DemiBold }
                SText { role: "sub"; text: pg.p.battery ? ({ "Charging": qsTr("충전 중"), "Discharging": qsTr("배터리 사용 중"), "Full": qsTr("완전히 충전됨"), "Not charging": qsTr("충전 안 함"), "Unknown": qsTr("상태를 알 수 없음") }[pg.p.battery.status] || pg.p.battery.status) : "" } }
            Item { Layout.fillWidth: true }
        }
    }

    // ---- 전원 모드 (delay-perfmode): 최고 성능 / 균형 / 절전, the same as the Control Center chip, asked before
    // switching. 게임 모드 is its own switch below (delay-gamemode, also Win+G).
    property string mode: PerfModes.canon(Theme.perfMode)
    property bool game: false
    function refreshGame() { win.call("sb.system.gamemode", [], function(r) { if (r && !r.error) pg.game = !!r.on }) }
    function setGame(on) {
        pg.game = on
        win.call("sb.system.set_gamemode", [on], function(r) {
            if (!(r && !r.error && r.ok === true)) win.toast(qsTr("게임 모드를 바꾸지 못했습니다"), "g:cross")
            pg.refreshGame()
        })
    }
    property string ask: ""
    function refreshMode() { win.call("sb.system.perfmode", [], function(r) { if (r && r.mode) { pg.mode = r.mode; Theme.perfMode = r.mode } }); refreshGame() }
    function askMode(m) { if (m !== pg.mode) { pg.ask = m; modeDialog.open() } }
    function applyMode(m) {
        pg.mode = m
        Theme.perfMode = m                 // opaque look and the chip at once; the script does the rest
        win.call("sb.system.set_perfmode", [m], function(r) { pg.refreshMode() })
    }

    SHeader { text: qsTr("전원") }
    SRow {
        key: "p-perfmode"; icon: "speedometer"; title: qsTr("전원 모드")
        subtitle: qsTr("성능과 배터리 사용의 균형 · 제어 센터에서도 바꿀 수 있어요")
        Item {
            id: chips
            // each part as wide as the longest name needs ("Best performance", "Höchstleistung" ...): 84 to 150 px;
            // a name longer than that (Russian) gets two lines or a smaller size inside its part
            FontMetrics { id: chipFm; font.family: Theme.font; font.pixelSize: 12; font.weight: Font.DemiBold }
            readonly property real nameW: Math.max.apply(null, PerfModes.modes.map(function (m) { return chipFm.advanceWidth(m.name) }))
            implicitWidth: PerfModes.modes.length * Math.min(150, Math.max(84, Math.ceil(nameW) + 28))
            implicitHeight: 32
            readonly property real segW: width / PerfModes.modes.length
            Rectangle { anchors.fill: parent; radius: height / 2; color: Theme.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05) }
            Rectangle {
                width: chips.segW; height: chips.height; radius: height / 2
                color: Theme.accent
                x: PerfModes.index(pg.mode) * chips.segW
                Behavior on x { NumberAnimation { duration: Theme.toggleMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeSpring } }
            }
            Repeater {
                model: PerfModes.modes
                delegate: Item {
                    id: seg
                    required property var modelData
                    required property int index
                    readonly property bool active: modelData.id === pg.mode
                    x: index * chips.segW; width: chips.segW; height: chips.height
                    scale: segMa.pressed ? 0.93 : 1
                    Behavior on scale { NumberAnimation { duration: Theme.pressMs; easing.type: Easing.OutCubic } }
                    Rectangle {
                        anchors.fill: parent; radius: height / 2; color: Theme.hover
                        opacity: segMa.containsMouse && !seg.active ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: Theme.fastMs } }
                    }
                    SText {
                        anchors.centerIn: parent
                        width: parent.width - 12; height: parent.height - 2
                        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                        wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideNone
                        fontSizeMode: Text.Fit; minimumPixelSize: 9; lineHeight: 0.92
                        text: seg.modelData.name
                        font.pixelSize: 12; font.weight: Font.DemiBold
                        color: seg.active ? Theme.textOnAccent : Theme.text1
                    }
                    MouseArea { id: segMa; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, segMa); anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pg.askMode(seg.modelData.id) }
                }
            }
        }
    }
    SDialog {
        id: modeDialog
        parent: pg
        title: qsTr("%1 모드로 바꿀까요?").arg(PerfModes.find(pg.ask).name)
        text: qsTr("바로 적용돼요. 언제든 되돌릴 수 있어요.")
        acceptText: qsTr("전환")
        cardWidth: 420
        onAccepted: { close(); pg.applyMode(pg.ask) }
        Repeater {
            model: pg.ask !== "" ? PerfModes.lines(pg.ask) : []
            delegate: RowLayout {
                required property string modelData
                Layout.fillWidth: true
                spacing: 9
                Rectangle { Layout.alignment: Qt.AlignTop; Layout.topMargin: Math.max(0, Math.round((bt.implicitHeight / Math.max(1, bt.lineCount) - 5) / 2)); width: 5; height: 5; radius: 2.5; color: Theme.accentText }
                SText { id: bt; text: modelData; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true }
            }
        }
    }

    SRow {
        key: "p-gamemode"; icon: "input-gaming"; title: qsTr("게임 모드")
        subtitle: pg.game ? qsTr("켜짐 · 최고 성능 전원, 창 효과와 백그라운드 작업 멈춤") : qsTr("게임할 때 켜세요 · Win+G 또는 제어 센터에서도 켤 수 있어요")
        SToggle { checked: pg.game; onToggled: (on) => pg.setGame(on) }
    }

    // (the power-profiles-daemon profile is part of the power mode above since round 17: no second "전원 모드")
    SHeader { text: qsTr("화면 및 절전") }
    SRow {
        key: "p-sleep"; icon: "g:monitor"; title: qsTr("다음 시간 후 화면 끄기")
        SDropdown { id: screenDd; model: pg.tmodel(pg.screenTimes); currentIndex: Math.max(0, pg.screenTimes.indexOf(pg.screenCur))
            onActivated: (i) => pg.apply(screenDd, "sb.system.set_timeout", ["screen", pg.screenTimes[i]], qsTr("화면 끄기 시간을 바꾸지 못했습니다")) }
    }
    SRow {
        icon: "g:moon"; title: qsTr("다음 시간 후 절전 모드로 전환")
        SDropdown { id: sleepDd; model: pg.tmodel(pg.sleepTimes); currentIndex: Math.max(0, pg.sleepTimes.indexOf(pg.sleepCur))
            onActivated: (i) => pg.apply(sleepDd, "sb.system.set_timeout", ["sleep", pg.sleepTimes[i]], qsTr("절전 시간을 바꾸지 못했습니다")) }
    }

    // ---- 전원 단추와 덮개, 충전 한도 (KDE's power window had these). powerdevilrc, all three profiles at once.
    SHeader { text: qsTr("전원 단추 및 덮개") }
    SRow {
        key: "p-button"; icon: "g:power"; title: qsTr("전원 단추를 누르면")
        SDropdown { id: btnDd; implicitWidth: 220; model: pg.btnActs.map(function(a) { return pg.actLabel(a) })
            currentIndex: pg.btnActs.indexOf(pg.p.button === undefined ? 8 : pg.p.button)
            displayText: pg.actLabel(pg.p.button === undefined ? 8 : pg.p.button)
            onActivated: (i) => pg.apply(btnDd, "sb.system.set_button", [pg.btnActs[i]], qsTr("전원 단추 동작을 바꾸지 못했습니다")) }
    }
    SRow {
        key: "p-lid"; visible: !!pg.p.hasLid; icon: "computer-laptop"; title: qsTr("노트북 덮개를 닫으면")
        SDropdown { id: lidDd; implicitWidth: 220; model: pg.lidActs.map(function(a) { return pg.actLabel(a) })
            currentIndex: pg.lidActs.indexOf(pg.p.lid === undefined ? 1 : pg.p.lid)
            displayText: pg.actLabel(pg.p.lid === undefined ? 1 : pg.p.lid)
            onActivated: (i) => pg.apply(lidDd, "sb.system.set_lid", [pg.lidActs[i]], qsTr("덮개 동작을 바꾸지 못했습니다")) }
    }
    SRow {
        key: "p-charge"; visible: (pg.p.chargeLimit || 0) > 0; icon: "battery-full"
        title: qsTr("충전 한도"); subtitle: qsTr("늘 전원을 꽂아 쓰는 노트북은 80%에서 멈추면 배터리가 오래갑니다")
        SDropdown { id: chgDd; implicitWidth: 220; model: pg.limits.map(function(v) { return v === 100 ? qsTr("끝까지 충전 (100%)") : qsTr("%1%에서 충전 멈춤").arg(v) })
            currentIndex: pg.limits.indexOf(pg.p.chargeLimit >= 100 ? 100 : pg.p.chargeLimit)
            displayText: (pg.p.chargeLimit || 100) >= 100 ? qsTr("끝까지 충전 (100%)") : qsTr("%1%에서 충전 멈춤").arg(pg.p.chargeLimit)
            onActivated: (i) => win.call("sb.system.set_charge_limit", [pg.limits[i]], function(r) {
                if (!r || r.ok !== true) { chgDd.sync(); if (!r || !r.cancelled) win.toast(qsTr("충전 한도를 바꾸지 못했습니다"), "g:cross") }
                pg.load()
            }) }
    }
    SRow { icon: "configure"; title: qsTr("고급 전원 설정"); subtitle: qsTr("배터리 사용 중, 배터리 부족일 때 따로 정하는 옵션"); chevron: true; onClicked: pg.navigate("poweradv") }
}
