// 하는 일: 고급 소리 설정 페이지예요. 100% 넘는 볼륨 허용, 시스템 소리 볼륨과 켜기/끄기, 사운드 카드별 프로필,
// 장치별 포트와 볼륨, 앱별 볼륨과 음소거를 바꿔요. (12-10: KDE의 kcm_pulseaudio 창 대신)
// 부르는 곳: 소리 페이지의 "고급 소리 설정" (registry.js의 soundadv).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

SPage {
    id: pg
    property var st: ({ cards: [], other: [], raise: false, feedback: true, event: { known: false, volume: 1, mute: false } })
    property var vols: ({})               // "kind:name" -> volume; a new reading only replaces these (rows stay)
    property bool loaded: false
    readonly property real vmax: st.raise ? 1.5 : 1.0
    function vkey(d) { return d.kind + ":" + d.name }
    function load() {
        win.call("sb.soundadv.state", [], function(r) {
            if (!r || r.error || !r.cards) return
            var v = {}, all = []
            r.cards.forEach(function(c) { all = all.concat(c.devices) }); all = all.concat(r.other)
            all.forEach(function(d) { v[pg.vkey(d)] = d.volume; d.volume = 0 })
            pg.vols = v
            if (JSON.stringify(r) !== JSON.stringify(pg.st)) pg.st = r       // same devices: the rows stay as they are
            pg.loaded = true
        })
    }
    // app streams: the same backend as the 소리 page
    property var apps: []
    property bool appsRead: false
    property double appTouched: 0
    function loadApps(force) {
        if (force !== true && Date.now() - appTouched < 4000) return
        win.call("sb.sound.apps", [], function(r) {
            if (!Array.isArray(r)) return
            pg.appsRead = true
            if (JSON.stringify(r) !== JSON.stringify(pg.apps)) pg.apps = r
        })
    }
    function refresh() { load(); loadApps(true) }
    // an action that did not save: toast, the control shows the real state again
    function apply(ctl, fn, args, msg) {
        win.call(fn, args, function(r) {
            if (!r || r.error || r.ok !== true) { if (ctl) ctl.sync(); win.toast(msg || qsTr("설정을 바꾸지 못했습니다"), "g:cross") }
            pg.load()
        })
    }
    // volume while dragging: one call at a time per slider, the newest value next
    property var volBusy: ({})
    property var volNext: ({})
    function setVol(k, fn, args) {
        if (volBusy[k]) { volNext[k] = [fn, args]; return }
        volBusy[k] = true
        if (k.indexOf("app") === 0) appTouched = Date.now()
        win.call(fn, args, function() {
            pg.volBusy[k] = false
            var n = pg.volNext[k]; pg.volNext[k] = null
            if (n) pg.setVol(k, n[0], n[1])
        })
    }
    function commitDev(d, v) {
        var k = vkey(d), m = Object.assign({}, vols); m[k] = v; vols = m
        setVol(k, "sb.soundadv.set_volume", [d.kind, d.name, v])
    }

    // ---- 볼륨
    SHeader { text: qsTr("볼륨") }
    SRow {
        icon: "audio-volume-high"; title: qsTr("100% 넘는 볼륨 허용"); subtitle: qsTr("소리를 최대 150%까지 키울 수 있습니다. 소리가 찌그러질 수 있습니다")
        SToggle { id: raiseTg; checked: pg.st.raise; onToggled: (on) => pg.apply(raiseTg, "sb.soundadv.set_raise", [on]) }
    }
    SRow {
        icon: "g:speaker"; title: qsTr("볼륨을 바꿀 때 소리 재생")
        SToggle { id: fbTg; checked: pg.st.feedback; onToggled: (on) => pg.apply(fbTg, "sb.soundadv.set_feedback", [on]) }
    }

    // ---- 시스템 소리 (알림, 경고 같은 이벤트 소리)
    SHeader { text: qsTr("시스템 소리") }
    SRow {
        icon: "preferences-desktop-notification-bell"; title: qsTr("시스템 소리 재생"); subtitle: qsTr("알림, 경고, 로그인 같은 이벤트 소리")
        SToggle { id: evTg; checked: !pg.st.event.mute; onToggled: (on) => pg.apply(evTg, "sb.soundadv.set_event", [null, !on]) }
    }
    SRow {
        icon: "audio-volume-medium"; title: qsTr("시스템 소리 볼륨"); enabled: !pg.st.event.mute
        Row { spacing: 14
            SText { text: Math.round(evSl.shown * 100); anchors.verticalCenter: parent.verticalCenter; width: 26; horizontalAlignment: Text.AlignRight }
            SSlider { id: evSl; anchors.verticalCenter: parent.verticalCenter; value: Math.min(1, pg.st.event.volume)
                onMoved: (v) => pg.setVol("event", "sb.soundadv.set_event", [v, null])
                onCommitted: (v) => pg.setVol("event", "sb.soundadv.set_event", [v, null]) }
        }
    }

    // ---- 장치: one block per sound card (profile, then each output / input with its port and volume)
    Component {
        id: devComp
        ColumnLayout {
            id: devBlk
            required property var modelData
            readonly property var d: modelData
            Layout.fillWidth: true; spacing: 4
            SRow {
                icon: devBlk.d.kind === "sink" ? "g:speaker" : "audio-input-microphone"
                title: devBlk.d.desc; subtitle: devBlk.d.kind === "sink" ? qsTr("출력") : qsTr("입력")
                Row { spacing: 14
                    SText { text: Math.round(sl.shown * 100); anchors.verticalCenter: parent.verticalCenter; width: 30; horizontalAlignment: Text.AlignRight }
                    SSlider { id: sl; anchors.verticalCenter: parent.verticalCenter; to: Math.max(pg.vmax, pg.vols[pg.vkey(devBlk.d)] || 0)
                        value: pg.vols[pg.vkey(devBlk.d)] !== undefined ? pg.vols[pg.vkey(devBlk.d)] : 0
                        onMoved: (v) => pg.setVol(pg.vkey(devBlk.d), "sb.soundadv.set_volume", [devBlk.d.kind, devBlk.d.name, v])
                        onCommitted: (v) => pg.commitDev(devBlk.d, v) }
                }
            }
            SRow {
                visible: devBlk.d.ports.length > 1
                icon: "audio-card"; title: qsTr("포트"); subtitle: qsTr("스피커, 헤드폰, 라인 출력처럼 소리가 나가거나 들어오는 단자")
                SDropdown { id: portDd; implicitWidth: 240
                    model: devBlk.d.ports.map(function(p) { return p.off ? qsTr("%1 (연결 안 됨)").arg(p.desc) : p.desc })
                    currentIndex: Math.max(0, devBlk.d.ports.map(function(p) { return p.name }).indexOf(devBlk.d.port))
                    onActivated: (i) => pg.apply(portDd, "sb.soundadv.set_port", [devBlk.d.kind, devBlk.d.name, devBlk.d.ports[i].name], qsTr("포트를 바꾸지 못했습니다")) }
            }
        }
    }
    SText { visible: pg.loaded && !pg.st.cards.length && !pg.st.other.length; text: qsTr("소리 장치를 찾지 못했습니다."); role: "sub" }
    Repeater {
        model: pg.st.cards
        delegate: ColumnLayout {
            id: cardBlk
            required property var modelData
            Layout.fillWidth: true; spacing: 4
            SHeader { text: cardBlk.modelData.desc }
            SRow {
                visible: cardBlk.modelData.profiles.length > 1
                icon: "audio-card"; title: qsTr("프로필"); subtitle: qsTr("스테레오, 서라운드, HDMI, 헤드셋 같은 사용 방식")
                SDropdown { id: profDd; implicitWidth: 260
                    model: cardBlk.modelData.profiles.map(function(p) { return p.desc })
                    currentIndex: Math.max(0, cardBlk.modelData.profiles.map(function(p) { return p.name }).indexOf(cardBlk.modelData.active))
                    onActivated: (i) => pg.apply(profDd, "sb.sound.set_profile", [cardBlk.modelData.name, cardBlk.modelData.profiles[i].name], qsTr("프로필을 바꾸지 못했습니다")) }
            }
            Repeater { model: cardBlk.modelData.devices; delegate: devComp }
        }
    }
    SHeader { visible: pg.st.other.length > 0; text: qsTr("기타 장치") }
    Repeater { model: pg.st.other; delegate: devComp }

    // ---- 앱 볼륨 (pactl sink-inputs), read again every 3 s while the page is on screen
    SHeader { text: qsTr("앱 볼륨") }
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
                    onClicked: { pg.appTouched = 0; win.call("sb.sound.set_app_mute", [modelData.id, !modelData.mute], function(r) {
                        if (!r || r.ok !== true) win.toast(qsTr("음소거를 바꾸지 못했습니다"), "g:cross")
                        pg.loadApps(true) }) } }
                SText { text: Math.round(asl.shown * 100); anchors.verticalCenter: parent.verticalCenter; width: 30; horizontalAlignment: Text.AlignRight }
                SSlider { id: asl; anchors.verticalCenter: parent.verticalCenter; to: Math.max(pg.vmax, modelData.volume); value: modelData.volume
                    onMoved: (v) => pg.setVol("app" + modelData.id, "sb.sound.set_app_volume", [modelData.id, v])
                    onCommitted: (v) => pg.setVol("app" + modelData.id, "sb.sound.set_app_volume", [modelData.id, v]) }
            }
        }
    }
    Timer { interval: 3000; repeat: true; running: pg.visible && Qt.application.state === Qt.ApplicationActive; onTriggered: pg.loadApps() }
}
