// 하는 일: 스토어의 앱 카드 한 장이에요 (아이콘, 이름, 설명, 설치 버튼). 누르면 앱 화면이 열려요.
// 부르는 곳: store/qml/main.qml 의 TileGrid (홈, 앱, 검색, Windows 앱 화면)
import QtQuick
import DelayUI
import DelaySys

// Store app card (the Store's first look, rounder): icon 52 at the top left, the name, one or two lines of
// description, a quiet line with size and where it comes from, and the install control across the whole
// bottom (it shows its progress inside itself). A green dot when installed. Pointed at: Delay Light around it.
// Click anywhere else: the app page.
Rectangle {
    id: card
    property var app: ({})
    property bool showDev: false
    readonly property bool installed: store.isInstalled(app)
    readonly property bool busy: app && app.id ? store.jobs[app.id] !== undefined : false
    signal open()
    width: 215; height: 210
    radius: Theme.rLg
    color: ma.pressed ? Theme.card2 : ma.containsMouse ? Theme.cardHover : Theme.card
    border.width: 1; border.color: card.busy ? Theme.accentBorder : Theme.rim
    Behavior on color { ColorAnimation { duration: Theme.ms(80) } }
    SLight { radius: card.radius; lit: ma.containsMouse || card.activeFocus || card.busy; strength: card.busy && !ma.containsMouse ? 0.6 : 1 }

    MouseArea { id: ma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: card.open() }
    // keyboard: the card is a Tab stop (Space / Enter open its page), its install control the next one
    activeFocusOnTab: true
    onActiveFocusChanged: Theme.focusRing(card, activeFocus)
    Keys.onPressed: (e) => {
        if (Theme.isActivate(e)) card.open()
        else if (e.key === Qt.Key_Up || e.key === Qt.Key_Left || e.key === Qt.Key_Down || e.key === Qt.Key_Right)
            Theme.focusStep(card, e.key === Qt.Key_Down || e.key === Qt.Key_Right)
        else return
        e.accepted = true
    }

    Rectangle { visible: card.installed && !card.busy; width: 9; height: 9; radius: 4.5; color: Theme.success
                anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 14 }
    SAppIcon { x: 16; y: 16; size: 52; source: card.app.icon || ""; fallback: "application-x-executable" }
    Column {
        x: 16; y: 78; width: parent.width - 32
        spacing: 3
        SText { width: parent.width; text: card.app.name || ""; font.pixelSize: 14; font.weight: Font.DemiBold; elide: Text.ElideRight }
        SText { width: parent.width; text: card.app.summary || ""; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap
                maximumLineCount: 2; elide: Text.ElideRight; lineHeight: 1.1 }
    }
    SText {
        x: 16; width: parent.width - 32; elide: Text.ElideRight
        anchors.bottom: action.top; anchors.bottomMargin: 8
        font.pixelSize: 11; color: Theme.text3
        text: [win.wantsProton(card.app.id) ? qsTr("Proton 권장") : "", win.fmtSize(card.app.size), win.srcShort(card.app.source, card.app.pkg),
               card.showDev && card.app.dev ? card.app.dev : ""].filter(function(s) { return !!s }).join(" · ")
    }
    InstallAction {
        id: action
        app: card.app
        x: 16; width: parent.width - 32; height: 32
        anchors.bottom: parent.bottom; anchors.bottomMargin: 14
    }
}
