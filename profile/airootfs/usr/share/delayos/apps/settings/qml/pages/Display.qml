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
    function apply(dd, fn, args, failText) {
        win.call(fn, args, function(r) {
            pg.loadOutputs(function() {
                dd.sync()
                if (!r || r.error || r.ok !== true) win.toast(failText, "g:cross")
                else if (r.token) pg.askKeep(r)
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
        title: "이 디스플레이 설정을 유지할까요?"
        text: pg.keepLeft + "초 후 이전 디스플레이 설정으로 돌아갑니다."
        acceptText: "변경 내용 유지"
        rejectText: "되돌리기"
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

    SHeader { text: pg.o ? "화면 " + (pg.sel + 1) + " · " + pg.o.name : "화면" }
    SRow {
        key: "d-bright"; icon: "g:sun"; title: "밝기"; subtitle: pg.bright.available ? "기본 제공 디스플레이의 밝기" : "이 디스플레이는 밝기 조절을 지원하지 않습니다"
        enabled: pg.bright.available
        SSlider { value: pg.bright.value
            onMoved: (v) => pg.setBright(v)
            onCommitted: (v) => { pg.bright = Object.assign({}, pg.bright, { value: v }); pg.setBright(v) } }
    }
    SRow {
        key: "d-night"; icon: "g:moon"; title: "야간 모드"; subtitle: "저녁에 화면 색을 따뜻하게 만들어 잠들기 쉽게 합니다"
        // the page state changes with the click, so the strength row below appears or goes at once
        SToggle { checked: pg.night.active
            onToggled: (on) => { pg.night = Object.assign({}, pg.night, { active: on }); win.call("sb.display.set_nightlight", [on], pg.loadNight) } }
    }
    SRow {
        visible: pg.night.active; icon: "g:sun"; title: "야간 모드 강도"
        SSlider { from: 6500; to: 2500; value: pg.night.temp
            onCommitted: (v) => { pg.night = Object.assign({}, pg.night, { temp: Math.round(v) }); win.call("sb.display.set_nightlight", [true, Math.round(v)]) } }
    }

    SHeader { text: "배율 및 레이아웃" }
    SRow {
        key: "d-scale"; icon: "zoom-in"; title: "배율"; subtitle: "텍스트, 앱 및 기타 항목의 크기"
        SDropdown {
            id: scaleDd
            model: pg.scaleList.map(function(s) { return Math.round(s * 100) + "%" + (s === 1 ? " (권장)" : pg.scales.indexOf(s) < 0 ? " (사용자 지정)" : "") })
            currentIndex: Math.max(0, pg.scaleList.indexOf(pg.curScale))
            onActivated: (i) => pg.apply(scaleDd, "sb.display.set_scale", [pg.o.name, pg.scaleList[i]], "배율을 바꾸지 못했습니다")
        }
    }
    SRow {
        key: "d-res"; icon: "g:monitor"; title: "디스플레이 해상도"; subtitle: "연결된 디스플레이에 맞게 해상도 조정"
        SDropdown {
            id: modeDd
            // wide enough for "2560 × 1440 (사용자 지정)" (180 cut it to "(사용자 지...")
            implicitWidth: 230
            model: pg.o ? pg.o.modes.map(function(m, i) { return m.label + (i === 0 ? " (권장)" : m.custom ? " (사용자 지정)" : "") }) : []
            currentIndex: {
                if (!pg.o || !pg.o.current) return 0
                for (var i = 0; i < pg.o.modes.length; i++) if (pg.o.modes[i].w === pg.o.current.w && pg.o.modes[i].h === pg.o.current.h) return i
                return 0
            }
            // the current refresh rate goes along: the backend keeps it at the new size (nearest one it has; a
            // size the monitor does not list is made at this rate). It used to send the size's first mode = 60 Hz.
            onActivated: (i) => { var m = pg.o.modes[i]; pg.apply(modeDd, "sb.display.set_mode", [pg.o.name, m.w, m.h, pg.o.current ? pg.o.current.r : 0], "해상도를 바꾸지 못했습니다") }
        }
    }
    SRow {
        key: "d-rot"; icon: "object-rotate-right"; title: "디스플레이 방향"
        SDropdown {
            id: rotDd
            model: ["가로", "세로", "가로(대칭 이동)", "세로(대칭 이동)"]
            currentIndex: pg.o ? Math.max(0, pg.rots.indexOf(pg.o.rotation)) : 0
            onActivated: (i) => pg.apply(rotDd, "sb.display.set_rotation", [pg.o.name, pg.rots[i]], "방향을 바꾸지 못했습니다")
        }
    }

    SHeader { text: "고급" }
    SRow {
        key: "d-rate"; icon: "speedometer"; title: "새로 고침 빈도"; subtitle: "빈도가 높을수록 움직임이 부드럽고 전력을 더 씁니다"
        SDropdown {
            id: rateDd
            model: pg.o ? pg.o.rates.map(function(r) { return r + "Hz" }) : []
            currentIndex: pg.o && pg.o.current ? Math.max(0, pg.o.rates.indexOf(Math.round(pg.o.current.r))) : 0
            onActivated: (i) => pg.apply(rateDd, "sb.display.set_rate", [pg.o.name, pg.o.rates[i]], "새로 고침 빈도를 바꾸지 못했습니다")
        }
    }
    SRow {
        icon: "g:gamepad"; title: "가변 새로 고침 빈도 (VRR)"; subtitle: "게임에서 화면 찢어짐을 줄입니다 (FreeSync / G-SYNC)"
        SDropdown {
            id: vrrDd
            model: ["사용 안 함", "항상", "전체 화면 앱에서만"]
            currentIndex: pg.o ? [0, 1, 2][pg.o.vrr] || 0 : 0
            onActivated: (i) => pg.apply(vrrDd, "sb.display.set_vrr", [pg.o.name, ["never", "always", "automatic"][i]], "VRR 설정을 바꾸지 못했습니다")
        }
    }
    SRow { icon: "g:monitor"; title: "추가 디스플레이 설정"; subtitle: "여러 디스플레이 배치, HDR, 색 프로필"; chevron: true; onClicked: sys.detach(["kcmshell6", "kcm_kscreen"]) }
}
