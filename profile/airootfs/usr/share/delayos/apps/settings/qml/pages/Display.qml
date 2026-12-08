// 하는 일: 설정 › 시스템 › 디스플레이 페이지예요. 밝기, 야간 모드, 배율, 해상도, 주사율, HDR을 바꿔요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 display 항목(file: "Display")을 보고 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// 시스템 › 디스플레이 (kscreen-doctor, KWin night light, PowerDevil brightness)
SPage {
    id: pg
    // brightness while dragging: one backend write at a time, the newest value next (single writer; the slider
    // itself already sends at most one value per 30 ms)
    // 주의(성능): 이걸 바꾸면 느려져요 — 밝기는 한 번에 하나만 보내고 마지막 값만 기억해요. 다 보내면 호출이 쌓여요.
    property bool brightBusy: false
    property var brightNext: null
    function setBright(v) {
        if (brightBusy) { brightNext = v; return }
        brightBusy = true
        win.call("sb.display.set_brightness", [v], function() {
            pg.brightBusy = false
            var n = pg.brightNext; pg.brightNext = null
            if (n !== null) pg.setBright(n)
        })
    }
    property var outs: []
    property int sel: 0
    readonly property var o: outs.length > sel ? outs[sel] : null
    property var night: ({ active: false, temp: 4500 })
    property var bright: ({ available: false, value: 1 })
    readonly property var scales: [1, 1.25, 1.5, 1.75, 2]
    // the output's real scale; one that is not in the list (110 % set with kscreen-doctor or the KDE module)
    // is shown as its own entry instead of the nearest one (which looked as if it were set)
    readonly property real curScale: o ? Math.round(o.scale * 100) / 100 : 1
    readonly property var scaleList: {
        var l = scales.slice()
        if (o && l.indexOf(curScale) < 0) { l.push(curScale); l.sort(function(a, b) { return a - b }) }
        return l
    }
    readonly property var rots: ["normal", "left", "inverted", "right"]
    readonly property var sides: ["left", "right", "above", "below"]
    function refresh() { load() }
    function loadNight() { win.call("sb.display.nightlight", [], function(r) { if (r && !r.error) pg.night = r }) }
    function loadOutputs(done) { win.call("sb.display.outputs", [], function(r) { if (r && r.outputs) pg.outs = r.outputs; if (done) done() }) }
    function load() {
        loadOutputs()
        loadNight()
        win.call("sb.display.brightness", [], function(r) { if (r && !r.error) pg.bright = r })
    }
    // A change goes through kscreen-doctor; afterwards the outputs are read again and the list shows what the
    // output really has (sync() drops the pick). When the change failed, the list used to keep the failed
    // pick (its currentIndex had not changed, so nothing told it); now it goes back, with a toast.
    // 바꾼 뒤에는 화면 정보를 다시 읽어서 목록을 실제 값에 맞춰요. 실패했으면 고른 값이 원래대로 돌아가요.
    function apply(dd, fn, args, failText) {
        win.call(fn, args, function(r) {
            pg.loadOutputs(function() {
                dd.sync()
                if (!r || r.error || r.ok !== true) win.toast(failText, "g:cross")
                else if (r.token) pg.askKeep(r)
            })
        })
    }
    // a switch (HDR, wide colour gamut): the outputs are read again afterwards, so a refused change flips back
    function applyToggle(sw, fn, on, failText) {
        var name = pg.o ? pg.o.name : ""
        if (!name) return
        win.call(fn, [name, on], function(r) {
            pg.loadOutputs(function() {
                sw.sync()
                if (!r || r.error || r.ok !== true) win.toast(failText, "g:cross")
            })
        })
    }
    // a new mode (resolution or refresh rate): "keep?" with a countdown. The backend puts the old mode back by
    // itself after 15 s unless it is kept (also when the screen stays black and nothing here can be clicked).
    property var keep: null
    property int keepLeft: 0
    property string keepOut: ""
    function askKeep(r) { pg.keep = r; pg.keepOut = pg.o ? pg.o.name : ""; pg.keepLeft = 15; keepTimer.restart(); keepDialog.open() }
    function keepNow() {
        keepTimer.stop(); keepDialog.close()
        if (pg.keep) win.call("sb.display.confirm_mode", [pg.keep.token], function() {})
        pg.keep = null
    }
    function revertNow() {
        keepTimer.stop(); keepDialog.close()
        var k = pg.keep; pg.keep = null
        if (!k) return
        win.call("sb.display.confirm_mode", [k.token], function() {
            win.call("sb.display.revert_mode", [pg.keepOut, k.old], function() { pg.loadOutputs(function() { modeDd.sync(); rateDd.sync() }) })
        })
    }
    // 해상도를 바꾼 뒤 15초를 세는 타이머예요. '유지할까요?' 창이 떠 있을 때만 돌고, 답이 없으면 되돌려요.
    Timer {
        id: keepTimer; interval: 1000; repeat: true
        onTriggered: {
            pg.keepLeft--
            // no answer: back to the old mode from here (the backend's own timer is only the fallback for a
            // closed Settings window)
            if (pg.keepLeft <= 0) pg.revertNow()
        }
    }
    SDialog {
        id: keepDialog
        parent: pg
        title: qsTr("이 디스플레이 설정을 유지할까요?")
        text: qsTr("%1초 후 이전 디스플레이 설정으로 돌아갑니다.").arg(pg.keepLeft)
        acceptText: qsTr("변경 내용 유지")
        rejectText: qsTr("되돌리기")
        cardWidth: 420
        onAccepted: pg.keepNow()
        onRejected: pg.revertNow()
    }

    // monitor picker
    Flow {
        Layout.fillWidth: true
        Layout.bottomMargin: 6
        spacing: 10
        visible: pg.outs.length > 1
        SListIn { repeater: outRep }
        Repeater {
            id: outRep
            model: pg.outs
            Rectangle {
                width: 130; height: 72; radius: Theme.rMd
                color: index === pg.sel ? Theme.accentSoft : Theme.card
                border.width: index === pg.sel ? 1.5 : 0; border.color: Theme.accentBorder
                Column { anchors.centerIn: parent; spacing: 2
                    SText { anchors.horizontalCenter: parent.horizontalCenter; text: (index + 1); font.pixelSize: 22; font.weight: Font.DemiBold }
                    SText { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.name; role: "sub" } }
                MouseArea { id: screenMa; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, screenMa); anchors.fill: parent; onClicked: pg.sel = index }
            }
        }
    }

    SHeader { text: pg.o ? qsTr("화면 ") + (pg.sel + 1) + " · " + pg.o.name : qsTr("화면") }
    SRow {
        key: "d-bright"; icon: "g:sun"; title: qsTr("밝기"); subtitle: pg.bright.available ? qsTr("기본 제공 디스플레이의 밝기") : qsTr("이 디스플레이는 밝기 조절을 지원하지 않습니다")
        enabled: pg.bright.available
        SSlider { value: pg.bright.value
            onMoved: (v) => pg.setBright(v)
            onCommitted: (v) => { pg.bright = Object.assign({}, pg.bright, { value: v }); pg.setBright(v) } }
    }
    SRow {
        key: "d-night"; icon: "g:moon"; title: qsTr("야간 모드"); subtitle: qsTr("저녁에 화면 색을 따뜻하게 만들어 잠들기 쉽게 합니다")
        // the page state changes with the click, so the strength row below appears or goes at once
        SToggle { checked: pg.night.active
            onToggled: (on) => { pg.night = Object.assign({}, pg.night, { active: on }); win.call("sb.display.set_nightlight", [on], pg.loadNight) } }
    }
    SRow {
        visible: pg.night.active; icon: "g:sun"; title: qsTr("야간 모드 강도")
        SSlider { from: 6500; to: 2500; value: pg.night.temp
            onCommitted: (v) => { pg.night = Object.assign({}, pg.night, { temp: Math.round(v) }); win.call("sb.display.set_nightlight", [true, Math.round(v)]) } }
    }

    SHeader { text: qsTr("배율 및 레이아웃") }
    SRow {
        key: "d-scale"; icon: "zoom-in"; title: qsTr("배율"); subtitle: qsTr("텍스트, 앱 및 기타 항목의 크기")
        SDropdown {
            id: scaleDd
            model: pg.scaleList.map(function(s) { return Math.round(s * 100) + "%" + (s === 1 ? qsTr(" (권장)") : pg.scales.indexOf(s) < 0 ? qsTr(" (사용자 지정)") : "") })
            currentIndex: Math.max(0, pg.scaleList.indexOf(pg.curScale))
            onActivated: (i) => pg.apply(scaleDd, "sb.display.set_scale", [pg.o.name, pg.scaleList[i]], qsTr("배율을 바꾸지 못했습니다"))
        }
    }
    SRow {
        key: "d-res"; icon: "g:monitor"; title: qsTr("디스플레이 해상도"); subtitle: qsTr("연결된 디스플레이에 맞게 해상도 조정")
        SDropdown {
            id: modeDd
            // wide enough for "2560 × 1440 (사용자 지정)" (180 cut it to "(사용자 지...")
            implicitWidth: 230
            model: pg.o ? pg.o.modes.map(function(m, i) { return m.label + (i === 0 ? qsTr(" (권장)") : m.custom ? qsTr(" (사용자 지정)") : "") }) : []
            currentIndex: {
                if (!pg.o || !pg.o.current) return 0
                for (var i = 0; i < pg.o.modes.length; i++) if (pg.o.modes[i].w === pg.o.current.w && pg.o.modes[i].h === pg.o.current.h) return i
                return 0
            }
            // the current refresh rate goes along: the backend keeps it at the new size (nearest one it has; a
            // size the monitor does not list is made at this rate). It used to send the size's first mode = 60 Hz.
            onActivated: (i) => { var m = pg.o.modes[i]; pg.apply(modeDd, "sb.display.set_mode", [pg.o.name, m.w, m.h, pg.o.current ? pg.o.current.r : 0], qsTr("해상도를 바꾸지 못했습니다")) }
        }
    }
    SRow {
        key: "d-rot"; icon: "object-rotate-right"; title: qsTr("디스플레이 방향")
        SDropdown {
            id: rotDd
            model: [qsTr("가로"), qsTr("세로"), qsTr("가로(대칭 이동)"), qsTr("세로(대칭 이동)")]
            currentIndex: pg.o ? Math.max(0, pg.rots.indexOf(pg.o.rotation)) : 0
            onActivated: (i) => pg.apply(rotDd, "sb.display.set_rotation", [pg.o.name, pg.rots[i]], qsTr("방향을 바꾸지 못했습니다"))
        }
    }

    // Several displays: main display, on/off and where it sits, here instead of KDE's own window (user feedback)
    SHeader { visible: pg.outs.length > 1; text: qsTr("여러 디스플레이") }
    SRow {
        visible: pg.outs.length > 1 && !!pg.o
        key: "d-primary"; icon: "g:monitor"; title: qsTr("주 디스플레이로 사용"); subtitle: qsTr("작업 표시줄, 새 창과 전체 화면 게임이 이 디스플레이에 나타납니다")
        SToggle { id: primSw; checked: !!pg.o && pg.o.primary; enabled: !!pg.o && !pg.o.primary && pg.o.enabled
            onToggled: (on) => pg.applyToggle(primSw, "sb.display.set_primary", on, qsTr("주 디스플레이를 바꾸지 못했습니다")) }
    }
    SRow {
        visible: pg.outs.length > 1 && !!pg.o
        icon: "g:monitor"; title: qsTr("이 디스플레이 사용"); subtitle: qsTr("끄면 이 디스플레이에 아무것도 표시하지 않습니다")
        SToggle { id: useSw; checked: !!pg.o && pg.o.enabled
            onToggled: (on) => pg.applyToggle(useSw, "sb.display.set_enabled", on, qsTr("켜져 있는 마지막 디스플레이는 끌 수 없습니다")) }
    }
    SRow {
        visible: pg.outs.length > 1 && !!pg.o && !pg.o.primary && pg.o.enabled
        key: "d-side"; icon: "view-split-left-right"; title: qsTr("위치"); subtitle: qsTr("마우스가 이 방향으로 넘어갑니다")
        SDropdown {
            id: sideDd
            model: [qsTr("주 디스플레이의 왼쪽"), qsTr("주 디스플레이의 오른쪽"), qsTr("주 디스플레이의 위"), qsTr("주 디스플레이의 아래")]
            currentIndex: pg.o ? Math.max(0, pg.sides.indexOf(pg.o.side)) : 0
            // "" = mirrored or overlapping: none of the four sides
            displayText: pg.o && pg.o.side === "" ? qsTr("미러링") : (index >= 0 && index < model.length ? model[index] : "")
            onActivated: (i) => pg.apply(sideDd, "sb.display.set_position", [pg.o.name, pg.sides[i]], qsTr("위치를 바꾸지 못했습니다"))
        }
    }

    SHeader { text: qsTr("고급") }
    SRow {
        key: "d-rate"; icon: "speedometer"; title: qsTr("새로 고침 빈도"); subtitle: qsTr("빈도가 높을수록 움직임이 부드럽고 전력을 더 씁니다")
        SDropdown {
            id: rateDd
            model: pg.o ? pg.o.rates.map(function(r) { return r + "Hz" }) : []
            currentIndex: pg.o && pg.o.current ? Math.max(0, pg.o.rates.indexOf(Math.round(pg.o.current.r))) : 0
            onActivated: (i) => pg.apply(rateDd, "sb.display.set_rate", [pg.o.name, pg.o.rates[i]], qsTr("새로 고침 빈도를 바꾸지 못했습니다"))
        }
    }
    SRow {
        icon: "g:gamepad"; title: qsTr("가변 새로 고침 빈도 (VRR)")
        // kscreen-doctor reports the VRR policy only for a display that can do it; DelayOS sets "전체 화면 앱에서만"
        // (Automatic) once for a display it has not seen (delay-display-defaults), a choice made here stays
        subtitle: !pg.o || pg.o.vrrCapable ? qsTr("게임에서 화면 찢어짐을 줄입니다 (FreeSync / G-SYNC)") : qsTr("이 디스플레이는 VRR을 지원하지 않습니다")
        enabled: !!pg.o && pg.o.vrrCapable
        SDropdown {
            id: vrrDd
            model: [qsTr("사용 안 함"), qsTr("항상"), qsTr("전체 화면 앱에서만")]
            currentIndex: pg.o ? [0, 1, 2][pg.o.vrr] || 0 : 0
            onActivated: (i) => pg.apply(vrrDd, "sb.display.set_vrr", [pg.o.name, ["never", "always", "automatic"][i]], qsTr("VRR 설정을 바꾸지 못했습니다"))
        }
    }
    // HDR and wide colour gamut: only on a display that reports the capability; off unless turned on here
    SRow {
        visible: !!pg.o && pg.o.hdrCapable
        icon: "g:sun"; title: qsTr("HDR 사용"); subtitle: qsTr("HDR 게임과 동영상을 더 밝고 생생하게 표시합니다")
        SToggle { id: hdrSw; checked: !!pg.o && pg.o.hdr; onToggled: (on) => pg.applyToggle(hdrSw, "sb.display.set_hdr", on, qsTr("HDR 설정을 바꾸지 못했습니다")) }
    }
    SRow {
        visible: !!pg.o && pg.o.wcgCapable && !pg.o.hdr
        icon: "g:monitor"; title: qsTr("넓은 색 영역"); subtitle: qsTr("모니터가 표시할 수 있는 더 넓은 색 범위를 씁니다")
        SToggle { id: wcgSw; checked: !!pg.o && pg.o.wcg; onToggled: (on) => pg.applyToggle(wcgSw, "sb.display.set_wcg", on, qsTr("색 영역 설정을 바꾸지 못했습니다")) }
    }
    // only the colour profile (ICC file) is left to KDE's display window; everything else is on this page
    SRow { icon: "g:monitor"; title: qsTr("색 프로필"); subtitle: qsTr("모니터 색 보정 파일(ICC) 지정"); chevron: true; onClicked: sys.detach(["kcmshell6", "kcm_kscreen"]) }
}
