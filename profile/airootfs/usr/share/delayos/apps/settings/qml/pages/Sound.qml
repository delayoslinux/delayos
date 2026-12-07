// 하는 일: 소리 페이지예요. 출력·입력 장치를 고르고 볼륨과 음소거를 바꿔요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 file: "Sound"를 보고 pages/Sound.qml을 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// 시스템 › 소리 (PipeWire via pactl)
SPage {
    id: pg
    property var d: ({ sinks: [], sources: [] })
    function load() { win.call("sb.sound.devices", [], function(r) { if (r && r.sinks) pg.d = r }) }
    function def(list) { for (var i = 0; i < list.length; i++) if (list[i].default) return list[i]; return list.length ? list[0] : null }
    function idx(list) { for (var i = 0; i < list.length; i++) if (list[i].default) return i; return 0 }
    readonly property var sink: def(d.sinks)
    readonly property var src: def(d.sources)
    function refresh() { load() }
    // volume while dragging: one pactl call at a time, the newest value next (calls in parallel could
    // finish out of order and leave an older volume set)
    // 볼륨을 끄는 동안 pactl은 한 번에 하나만 돌리고, 가장 마지막 값만 다음 차례로 보내요 (순서가 뒤바뀌지 않게).
    property var volBusy: ({})
    property var volNext: ({})
    function setVol(kind, name, v) {
        if (volBusy[kind]) { volNext[kind] = [name, v]; return }
        volBusy[kind] = true
        win.call("sb.sound.set_volume", [kind, name, v], function() {
            pg.volBusy[kind] = false
            var n = pg.volNext[kind]; pg.volNext[kind] = null
            if (n) pg.setVol(kind, n[0], n[1])
        })
    }

    SHeader { text: qsTr("출력") }
    SRow {
        key: "s-out"; icon: "g:speaker"; title: qsTr("소리를 재생할 장치 선택"); subtitle: pg.d.sinks.length ? "" : qsTr("출력 장치를 찾지 못했습니다")
        SDropdown { implicitWidth: 240; model: pg.d.sinks.map(function(s) { return s.desc }); currentIndex: pg.idx(pg.d.sinks)
            onActivated: (i) => win.call("sb.sound.set_default", ["sink", pg.d.sinks[i].name], pg.load) }
    }
    SRow {
        icon: pg.sink && pg.sink.mute ? "audio-volume-muted" : "audio-volume-high"; title: qsTr("볼륨")
        enabled: !!pg.sink
        Row { spacing: 14
            SText { text: pg.sink ? Math.round(volSlider.shown * 100) : ""; anchors.verticalCenter: parent.verticalCenter; width: 26; horizontalAlignment: Text.AlignRight }
            SSlider { id: volSlider; value: pg.sink ? pg.sink.volume : 0; onMoved: (v) => pg.setVol("sink", pg.sink.name, v); onCommitted: (v) => pg.setVol("sink", pg.sink.name, v); anchors.verticalCenter: parent.verticalCenter }
        }
    }
    SRow {
        icon: "audio-volume-muted"; title: qsTr("음소거"); enabled: !!pg.sink
        SToggle { checked: pg.sink ? pg.sink.mute : false; onToggled: (on) => win.call("sb.sound.set_mute", ["sink", pg.sink.name, on], pg.load) }
    }

    SHeader { text: qsTr("입력") }
    SRow {
        key: "s-in"; icon: "audio-input-microphone"; title: qsTr("말하거나 녹음할 장치 선택"); subtitle: pg.d.sources.length ? "" : qsTr("마이크를 찾지 못했습니다")
        SDropdown { implicitWidth: 240; model: pg.d.sources.map(function(s) { return s.desc }); currentIndex: pg.idx(pg.d.sources)
            onActivated: (i) => win.call("sb.sound.set_default", ["source", pg.d.sources[i].name], pg.load) }
    }
    SRow {
        icon: "audio-input-microphone"; title: qsTr("입력 볼륨"); enabled: !!pg.src
        SSlider { value: pg.src ? pg.src.volume : 0; onMoved: (v) => pg.setVol("source", pg.src.name, v); onCommitted: (v) => pg.setVol("source", pg.src.name, v) }
    }

    SHeader { text: qsTr("고급") }
    SRow { icon: "g:speaker"; title: qsTr("추가 소리 설정"); subtitle: qsTr("장치 프로필, 앱별 볼륨, 시스템 소리"); chevron: true; onClicked: sys.detach(["kcmshell6", "kcm_pulseaudio"]) }
}
