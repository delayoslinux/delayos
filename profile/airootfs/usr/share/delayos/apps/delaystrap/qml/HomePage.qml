// 하는 일: 홈 페이지예요 — [플레이] 카드(처음 설정 중에는 진행 상황), 최근 플레이, 내 게임 목록, Sober 설치·동의 대화상자.
// 부르는 곳: main.qml 의 페이지 Loader(files.home). 창을 열면 맨 처음 보이는 페이지예요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// 홈: play, recent games (dsback.history, written by the log watcher), saved games (deep links), Sober status.
// No network here: the avatar catalog and server lists of other bootstrappers need Roblox web APIs and are
// not part of DelayStrap (docs/ko/delaystrap.md).
Page {
    id: pg
    icon: "g:gamepad"
    title: "DelayStrap"
    subtitle: qsTr("Sober로 Roblox를 실행합니다. 웹사이트의 [플레이] 버튼도 여기로 연결됩니다.")
    property var games: []

    // ---- 최근 플레이: read when the page opens and when the window comes to the front again (no timer) ----
    property var recent: []
    property real nowSec: Date.now() / 1000         // the "N분 전" texts are counted from the last read
    readonly property bool historyOn: (app.st.opts || {}).history !== "0"
    readonly property bool canPlay: app.job === "" && !app.setupActive
    function loadRecent() {
        if (!pg.historyOn) { if (pg.recent.length) pg.recent = []; return }
        app.call("dsback.history", [], function(r) {
            if (!pg.historyOn) return               // (turned off while the answer was on its way)
            var a = Array.isArray(r) ? r.filter(function(e) { return e && /^[0-9]+$/.test(String(e.place)) }) : []
            a.sort(function(p, q) { return (q.last || 0) - (p.last || 0) })
            a = a.slice(0, 8)
            pg.nowSec = Date.now() / 1000
            // (the same list again: the tiles stay as they are instead of being built anew on every focus)
            if (JSON.stringify(a) !== JSON.stringify(pg.recent)) pg.recent = a
        })
    }
    function ago(t) {
        if (!t) return ""
        var d = Math.max(0, pg.nowSec - (Number(t) || 0))
        if (d < 60) return qsTr("방금 전")
        if (d < 3600) return qsTr("%1분 전").arg(Math.floor(d / 60))
        if (d < 86400) return qsTr("%1시간 전").arg(Math.floor(d / 3600))
        if (d < 86400 * 7) return qsTr("%1일 전").arg(Math.floor(d / 86400))
        if (d < 86400 * 30) return qsTr("%1주 전").arg(Math.floor(d / (86400 * 7)))
        if (d < 86400 * 365) return qsTr("%1개월 전").arg(Math.floor(d / (86400 * 30)))
        return qsTr("%1년 전").arg(Math.floor(d / (86400 * 365)))
    }
    function played(secs) {
        var m = Math.floor((Number(secs) || 0) / 60)
        if (m < 1) return qsTr("1분 미만")
        if (m < 60) return qsTr("%1분").arg(m)
        return m % 60 ? qsTr("%1시간 %2분").arg(Math.floor(m / 60)).arg(m % 60) : qsTr("%1시간").arg(Math.floor(m / 60))
    }
    function removeRecent(place) {
        app.call("dsback.history_remove", [String(place)], function(r) {
            if (r && r.ok) pg.loadRecent(); else toast.show(qsTr("지우지 못했습니다"), "g:cross") })
    }
    onHistoryOnChanged: loadRecent()

    // the guided setup's line when the backend sent a stage without words
    readonly property string setupLine: app.setupText !== "" ? app.setupText : (({
        install: qsTr("Sober를 설치하는 중…"), terms: qsTr("Sober를 준비하는 중…"), download: qsTr("Roblox를 내려받는 중…"),
        configure: qsTr("설정을 적용하는 중…"), start: qsTr("Roblox를 시작하는 중…"),
        manual: qsTr("Sober 창에서 설정을 마쳐 주세요."), error: qsTr("설정을 마치지 못했습니다.") })[app.setupStage] || "")

    Component.onCompleted: {
        if (app.playAfterInstall && !app.st.installed && app.job === "") installDlg.open()
        if (app.consentWanted) consentDlg.open()
        // 주의(성능): 이걸 바꾸면 느려져요 — 내 게임과 최근 플레이는 페이지가 뜬 뒤 뒤에서 읽어 와요(첫 화면이 기다리지 않아요)
        app.call("dsback.games", [], function(r) { if (Array.isArray(r) && r.length) { pg.games = r; gamesIn.play() } })
        loadRecent()
    }
    // 내 게임 arrives after the page is up: the tiles fade up from 35 % (swapMs). The play card's own state
    // (설치 후 플레이 -> 설치 중 -> 플레이, and the guided setup's status) cross-fades in place.
    SAppear { id: gamesIn; target: gamesFlow }
    SAppear { id: cardIn; target: playRow }
    readonly property bool installed: !!app.st.installed
    readonly property bool installing: app.job === "install"
    readonly property bool settingUp: app.setupActive
    onInstalledChanged: cardIn.play()
    onInstallingChanged: cardIn.play()
    onSettingUpChanged: cardIn.play()
    // 설치 대화상자는 이 페이지에만 있어요. 다른 곳(관리자, 시작 화면)은 app.installAsk 숫자를 올려서 열어 달라고 해요
    Connections {
        target: app
        function onInstallAskChanged() { if (!app.st.installed && app.job === "") installDlg.open() }
        function onConsentWantedChanged() { if (app.consentWanted) consentDlg.open() }
        function onActiveChanged() { if (app.active) pg.loadRecent() }      // back from the game: the list is read again
    }
    // 홈 was left while the question was open (the card goes away with the page): that counts as 취소
    Component.onDestruction: if (app.consentWanted) { app.consentWanted = false; app.setupConsentCancelled() }

    // play card
    Rectangle {
        Layout.fillWidth: true; Layout.preferredHeight: 132; radius: Theme.rMd
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, Theme.dark ? 0.38 : 0.20) }
            GradientStop { position: 1; color: Theme.card }
        }
        border.width: 1; border.color: Theme.rim
        RowLayout {
            id: playRow
            anchors.fill: parent; anchors.margins: 22; spacing: 18
            SAppIcon { source: "delayos-delaystrap"; size: 72 }
            ColumnLayout {
                Layout.fillWidth: true; spacing: 4
                SText { text: "Roblox Player"; font.pixelSize: 20; font.weight: Font.DemiBold }
                SText { role: "sub"; font.pixelSize: 13; Layout.fillWidth: true; wrapMode: Text.Wrap
                    text: app.setupActive ? pg.setupLine + (app.setupPercent >= 0 && app.setupStage !== "error" ? " " + Math.round(app.setupPercent) + "%" : "")
                          : app.job === "install" ? qsTr("Sober 설치 중… ") + (app.frac >= 0 ? Math.round(app.frac * 100) + "%" : "")
                          : !app.st.installed ? qsTr("Sober가 아직 설치되지 않았습니다. 처음 한 번 Flathub에서 내려받습니다.")
                          : "Sober " + (app.st.version || "") + " · " + ({ latency: qsTr("저지연"), balanced: qsTr("균형"), quality: qsTr("고화질"), potato: qsTr("저사양") }[(app.st.opts || {}).preset] || qsTr("저지연")) + qsTr(" 프리셋")
                          + ((app.st.opts || {}).vsync === "1" ? qsTr(" · 수직 동기화") : qsTr(" · 수직 동기화 끔")) }
                SProgress { visible: app.job === "install" && !app.setupActive; Layout.fillWidth: true; value: Math.max(0, app.frac); indeterminate: app.frac < 0 }
                // guided setup: one thin bar under the status line (it runs without a value while the percent is not known)
                SProgress { visible: app.setupActive && app.setupStage !== "error" && app.setupStage !== "manual"; Layout.fillWidth: true
                            value: Math.max(0, app.setupPercent) / 100; indeterminate: app.setupPercent < 0 }
                SText { visible: app.pendingUri !== "" && !app.setupActive; role: "sub"; color: Theme.accentText; text: qsTr("웹사이트에서 연 게임이 기다리고 있습니다") }
            }
            // guided setup: 취소 in place of 플레이 (닫기 once it has stopped with an error)
            SButton {
                visible: app.setupActive
                implicitHeight: 36; implicitWidth: 92
                text: app.setupStage === "error" ? qsTr("닫기") : qsTr("취소")
                onClicked: app.setupCancel()
            }
            SButton {
                visible: !app.setupActive
                kind: "accent"; implicitHeight: 44; implicitWidth: 132; fontSize: 15
                icon: app.st.installed ? "g:power" : "g:package"
                text: app.st.installed ? qsTr("플레이") : qsTr("설치 후 플레이")
                busy: app.job === "install"
                enabled: app.job === ""
                onClicked: { if (app.st.installed) app.play(app.pendingUri); else { app.playAfterInstall = true; installDlg.open() } }
            }
        }
    }

    // 최근 플레이: not shown (and no tile is built) while the list is empty or the option is off
    RowLayout {
        visible: pg.recent.length > 0
        Layout.fillWidth: true; Layout.topMargin: 16; Layout.bottomMargin: 4; spacing: 8
        SText { text: qsTr("최근 플레이"); role: "header"; Layout.fillWidth: true }
        SButton { kind: "link"; text: qsTr("기록 지우기"); onClicked: clearDlg.open() }
    }
    Flow {
        visible: pg.recent.length > 0
        Layout.fillWidth: true; spacing: 8
        Repeater {
            model: pg.recent
            Rectangle {
                id: tile
                required property var modelData
                readonly property string place: String(tile.modelData.place)
                width: 264; height: 64; radius: Theme.rMd; color: rma.containsMouse ? Theme.cardHover : Theme.card
                opacity: pg.canPlay ? 1 : 0.55
                MouseArea {
                    id: rma
                    anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus)
                    Keys.onPressed: (e) => Theme.keyClick(e, rma)
                    onClicked: if (pg.canPlay) app.play("roblox://experiences/start?placeId=" + tile.place)
                }
                RowLayout { anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 6; spacing: 10
                    STile { icon: "g:gamepad"; glyph: Theme.accent; size: 36 }
                    ColumnLayout { spacing: 1; Layout.fillWidth: true
                        SText { text: tile.modelData.name ? String(tile.modelData.name) : qsTr("장소 %1").arg(tile.place); Layout.fillWidth: true; elide: Text.ElideRight }
                        SText { text: pg.ago(tile.modelData.last) + " · " + pg.played(tile.modelData.secs); role: "sub"; Layout.fillWidth: true; elide: Text.ElideRight } }
                    // small remove button (declared after the tile's own click area, so it is on top of it)
                    Rectangle {
                        Layout.preferredWidth: 24; Layout.preferredHeight: 24; radius: 12
                        color: xma.containsMouse ? Theme.hoverStrong : "transparent"
                        SIcon { anchors.centerIn: parent; name: "g:cross"; size: 11; tint: Theme.text3 }
                        MouseArea {
                            id: xma
                            anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus)
                            Keys.onPressed: (e) => Theme.keyClick(e, xma)
                            onClicked: pg.removeRecent(tile.place)
                        }
                    }
                }
            }
        }
    }

    SHeader { text: qsTr("내 게임") }
    SText { visible: pg.games.length === 0; role: "sub"; Layout.fillWidth: true; wrapMode: Text.Wrap
        text: qsTr("바로 가기 › 게임 바로 가기에서 Place ID나 비공개 서버 링크로 게임을 추가하면 여기서 바로 들어갈 수 있습니다.") }
    Flow {
        id: gamesFlow
        Layout.fillWidth: true; spacing: 8
        Repeater {
            model: pg.games
            Rectangle {
                width: 196; height: 64; radius: Theme.rMd; color: gma.containsMouse ? Theme.cardHover : Theme.card
                RowLayout { anchors.fill: parent; anchors.margins: 10; spacing: 10
                    STile { icon: modelData.kind === "private" ? "g:shield" : "g:gamepad"; glyph: Theme.accent; size: 36 }
                    ColumnLayout { spacing: 1; Layout.fillWidth: true
                        SText { text: modelData.name; Layout.fillWidth: true }
                        SText { text: modelData.kind === "private" ? qsTr("비공개 서버") : "Place " + modelData.place; role: "sub"; Layout.fillWidth: true } } }
                MouseArea { id: gma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: app.play(modelData.uri) }
            }
        }
    }

    SHeader { text: qsTr("빠른 설정") }
    SRow { icon: "g:monitor"; title: qsTr("설정"); subtitle: qsTr("프리셋, 렌더러(Vulkan/OpenGL), 그래픽 최적화, GameMode"); chevron: true; onClicked: app.go("sober") }
    SRow { icon: "g:hdd"; title: qsTr("관리자"); subtitle: app.st.installed ? "Sober " + (app.st.version || "") + qsTr(" · 업데이트, 복구, 제거") : qsTr("Sober 설치"); chevron: true; onClicked: app.go("manager") }

    SDialog {
        id: installDlg
        parent: app.contentItem
        title: qsTr("Sober 설치")
        acceptText: qsTr("설치")
        cardWidth: 460
        SText { Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 13
            text: qsTr("Flathub에서 Sober(org.vinegarhq.Sober, VinegarHQ 제작, 무료·소스 비공개)와 필요한 런타임을 내려받습니다(처음에는 약 1.7 GB). Sober 이용 약관이 적용되며, Sober는 처음 실행할 때 약관 동의를 묻고 Roblox Android 앱을 직접 내려받습니다.") }
        SButton { kind: "link"; text: qsTr("Sober 이용 약관 보기"); onClicked: sys.openUrl("https://sober.vinegarhq.org/notice.txt") }
        onAccepted: { close(); app.installSober() }
        onRejected: app.playAfterInstall = false
    }
    SDialog {
        id: clearDlg
        parent: app.contentItem
        title: qsTr("최근 플레이 기록을 지울까요?")
        text: qsTr("홈의 최근 플레이 목록과 플레이 시간이 모두 지워집니다. 게임과 계정에는 영향이 없습니다.")
        acceptText: qsTr("지우기")
        onAccepted: { close(); app.call("dsback.history_clear", [], function(r) { pg.loadRecent() }) }
    }
    // asked once before the guided Sober setup (app.openSetupConsent()); the answers go out as app signals
    SetupConsent {
        id: consentDlg
        parent: app.contentItem
        onAgreed: { app.consentWanted = false; app.setupConsentAgreed() }
        onManual: { app.consentWanted = false; app.setupConsentManual() }
        onCancelled: { app.consentWanted = false; app.setupConsentCancelled() }
    }
}
