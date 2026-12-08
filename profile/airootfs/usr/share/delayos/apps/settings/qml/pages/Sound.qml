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
    // 앱 볼륨과 장치 프로필 (KDE 소리 창에 있던 것)
    property var apps: []
    property bool appsRead: false
    property var cards: []
    property double appTouched: 0       // last drag / click on an app row: the 3 s re-read waits, so a row is not rebuilt under the mouse
    function loadApps(force) {
        if (force !== true && Date.now() - appTouched < 4000) return
        win.call("sb.sound.apps", [], function(r) {
            if (!Array.isArray(r)) return
            pg.appsRead = true
            if (JSON.stringify(r) !== JSON.stringify(pg.apps)) pg.apps = r      // same list: the rows stay as they are
        })
    }
    function loadCards() { win.call("sb.sound.cards", [], function(r) { if (Array.isArray(r)) pg.cards = r }) }
    function refresh() { load(); loadApps(true); loadCards() }
    // volume while dragging: one pactl call at a time, the newest value next (calls in parallel could
    // finish out of order and leave an older volume set)
    // 볼륨을 끄는 동안 pactl은 한 번에 하나만 돌리고, 가장 마지막 값만 다음 차례로 보내요 (순서가 뒤바뀌지 않게).
    property var volBusy: ({})
    property var volNext: ({})
    function setVol(kind, name, v) {
        if (volBusy[kind]) { volNext[kind] = [name, v]; return }
        volBusy[kind] = true
        var app = kind.indexOf("app") === 0           // "app<id>": the volume of one app's stream
        if (app) appTouched = Date.now()
        win.call(app ? "sb.sound.set_app_volume" : "sb.sound.set_volume", app ? [name, v] : [kind, name, v], function() {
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

    // ---- 앱 볼륨 (pactl sink-inputs): every app that plays now, its own volume and mute. Read when the page
    // shows and every 3 s while it is on screen (an app that starts playing appears without reopening the page).
    SHeader { text: qsTr("앱 볼륨"); property string key: "s-apps"; function highlight() {} }
    SText { visible: pg.appsRead && !pg.apps.length; text: qsTr("지금 소리를 내는 앱이 없습니다."); role: "sub"; Layout.bottomMargin: 4 }
    SListIn { repeater: appRep }
    Repeater {
        id: appRep
        model: pg.apps
        SRow {
            appIcon: modelData.icon; icon: modelData.icon ? "" : "g:speaker"
            title: modelData.name; subtitle: modelData.media !== modelData.name ? modelData.media : ""
            Row { spacing: 10
                SButton { anchors.verticalCenter: parent.verticalCenter; icon: modelData.mute ? "audio-volume-muted" : "audio-volume-high"
                    text: modelData.mute ? qsTr("음소거 해제") : qsTr("음소거")
                    onClicked: { pg.appTouched = 0; win.call("sb.sound.set_app_mute", [modelData.id, !modelData.mute], function() { pg.loadApps(true) }) } }
                SSlider { anchors.verticalCenter: parent.verticalCenter; value: modelData.volume
                    onMoved: (v) => pg.setVol("app" + modelData.id, modelData.id, v)
                    onCommitted: (v) => pg.setVol("app" + modelData.id, modelData.id, v) }
            }
        }
    }
    Timer { interval: 3000; repeat: true; running: pg.visible && !pg.prebuilt && Qt.application.state === Qt.ApplicationActive; onTriggered: pg.loadApps() }

    // ---- 장치 프로필 (pactl cards): stereo / surround / HDMI / headset, or the card off
    SHeader { text: qsTr("장치 프로필"); visible: pg.cards.length > 0; property string key: "s-profile"; function highlight() {} }
    Repeater {
        model: pg.cards
        SRow {
            icon: "g:speaker"; title: modelData.desc
            SDropdown { id: profDd; implicitWidth: 260; model: modelData.profiles.map(function(p) { return p.desc })
                currentIndex: modelData.profiles.map(function(p) { return p.name }).indexOf(modelData.active)
                onActivated: (i) => win.call("sb.sound.set_profile", [modelData.name, modelData.profiles[i].name], function(r) {
                    if (!r || r.ok !== true) { profDd.sync(); win.toast(qsTr("프로필을 바꾸지 못했습니다"), "g:cross") }
                    pg.load(); pg.loadCards()
                }) }
        }
    }

    SHeader { text: qsTr("고급") }
    // KDE's sound window keeps only the rarer options now: the volume of system sounds, per-device ports and the
    // volume limit above 100 %
    SRow { icon: "g:speaker"; title: qsTr("고급 소리 설정"); subtitle: qsTr("시스템 소리 볼륨, 장치 포트, 100% 넘는 볼륨"); chevron: true; onClicked: sys.detach(["kcmshell6", "kcm_pulseaudio"]) }
}
