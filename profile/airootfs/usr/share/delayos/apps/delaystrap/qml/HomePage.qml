// 하는 일: 홈 페이지예요 — [플레이] 카드, 내 게임 목록, Sober 설치 대화상자.
// 부르는 곳: main.qml 의 페이지 Loader(files.home). 창을 열면 맨 처음 보이는 페이지예요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// 홈: play, saved games (deep links), Sober status. No network here: the avatar catalog and server lists of
// other bootstrappers need Roblox web APIs and are not part of DelayStrap (docs/ko/delaystrap.md).
Page {
    id: pg
    icon: "g:gamepad"
    title: "DelayStrap"
    subtitle: qsTr("Sober로 Roblox를 실행합니다. 웹사이트의 [플레이] 버튼도 여기로 연결됩니다.")
    property var games: []
    Component.onCompleted: {
        if (app.playAfterInstall && !app.st.installed && app.job === "") installDlg.open()
        // 주의(성능): 이걸 바꾸면 느려져요 — 내 게임은 페이지가 뜬 뒤 뒤에서 읽어 와요(첫 화면이 기다리지 않아요)
        app.call("dsback.games", [], function(r) { if (Array.isArray(r) && r.length) { pg.games = r; gamesIn.play() } })
    }
    // 내 게임 arrives after the page is up: the tiles fade up from 35 % (swapMs). The play card's own state
    // (설치 후 플레이 -> 설치 중 -> 플레이) cross-fades in place.
    SAppear { id: gamesIn; target: gamesFlow }
    SAppear { id: cardIn; target: playRow }
    readonly property bool installed: !!app.st.installed
    readonly property bool installing: app.job === "install"
    onInstalledChanged: cardIn.play()
    onInstallingChanged: cardIn.play()
    // 설치 대화상자는 이 페이지에만 있어요. 다른 곳(관리자, 마법사)은 app.installAsk 숫자를 올려서 열어 달라고 해요
    Connections { target: app; function onInstallAskChanged() { if (!app.st.installed && app.job === "") installDlg.open() } }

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
                    text: app.job === "install" ? qsTr("Sober 설치 중… ") + (app.frac >= 0 ? Math.round(app.frac * 100) + "%" : "")
                          : !app.st.installed ? qsTr("Sober가 아직 설치되지 않았습니다. 처음 한 번 Flathub에서 내려받습니다.")
                          : "Sober " + (app.st.version || "") + " · " + ({ latency: qsTr("저지연"), balanced: qsTr("균형"), quality: qsTr("고화질"), potato: qsTr("저사양") }[(app.st.opts || {}).preset] || qsTr("저지연")) + qsTr(" 프리셋")
                          + ((app.st.opts || {}).vsync === "1" ? qsTr(" · 수직 동기화") : qsTr(" · 수직 동기화 끔")) }
                SProgress { visible: app.job === "install"; Layout.fillWidth: true; value: Math.max(0, app.frac); indeterminate: app.frac < 0 }
                SText { visible: app.pendingUri !== ""; role: "sub"; color: Theme.accentText; text: qsTr("웹사이트에서 연 게임이 기다리고 있습니다") }
            }
            SButton {
                kind: "accent"; implicitHeight: 44; implicitWidth: 132; fontSize: 15
                icon: app.st.installed ? "g:power" : "g:package"
                text: app.st.installed ? qsTr("플레이") : qsTr("설치 후 플레이")
                busy: app.job === "install"
                enabled: app.job === ""
                onClicked: { if (app.st.installed) app.play(app.pendingUri); else { app.playAfterInstall = true; installDlg.open() } }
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
}
