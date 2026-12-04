import QtQuick
import DelayUI
import DelaySys

// Store app tile (DelayOS layout): a wide, low row tile. Icon 44 on the left, name, one-line description and a
// quiet line with size and where it comes from; the install control sits at the right end and shows its
// progress inside itself. No ratings. Click anywhere else: the app page.
Rectangle {
    id: card
    property var app: ({})
    property bool showDev: false
    readonly property bool installed: store.isInstalled(app)
    signal open()
    width: 320; height: 84
    radius: Theme.rMd
    color: ma.pressed ? Theme.card2 : ma.containsMouse ? Theme.cardHover : Theme.card
    border.width: 1; border.color: Theme.rim
    Behavior on color { ColorAnimation { duration: Theme.ms(80) } }

    MouseArea { id: ma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: card.open() }
    // keyboard: the tile is a Tab stop (Space / Enter open its page), its install control the next one
    activeFocusOnTab: true
    onActiveFocusChanged: Theme.focusRing(card, activeFocus)
    Keys.onPressed: (e) => {
        if (Theme.isActivate(e)) card.open()
        else if (e.key === Qt.Key_Up || e.key === Qt.Key_Left || e.key === Qt.Key_Down || e.key === Qt.Key_Right)
            Theme.focusStep(card, e.key === Qt.Key_Down || e.key === Qt.Key_Right)
        else return
        e.accepted = true
    }

    SAppIcon { x: 16; anchors.verticalCenter: parent.verticalCenter; size: 44; source: card.app.icon || ""; fallback: "application-x-executable" }
    Column {
        x: 72; anchors.verticalCenter: parent.verticalCenter
        width: parent.width - 72 - action.width - 28
        spacing: 2
        SText { width: parent.width; text: card.app.name || ""; font.pixelSize: 14; font.weight: Font.DemiBold; elide: Text.ElideRight }
        SText { width: parent.width; text: card.app.summary || ""; role: "sub"; font.pixelSize: 12; elide: Text.ElideRight; maximumLineCount: 1 }
        Row {
            spacing: 5
            SIcon { visible: card.installed; name: "g:check"; size: 11; tint: Theme.success; anchors.verticalCenter: parent.verticalCenter }
            SText {
                width: Math.min(implicitWidth, card.width - 72 - action.width - 46); elide: Text.ElideRight
                font.pixelSize: 11; color: Theme.text3
                text: [win.wantsProton(card.app.id) ? qsTr("Proton 권장") : "", card.installed ? qsTr("설치됨") : "", win.fmtSize(card.app.size), win.srcShort(card.app.source),
                       card.showDev && card.app.dev ? card.app.dev : ""].filter(function(s) { return !!s }).join(" · ")
            }
        }
    }
    InstallAction {
        id: action
        app: card.app
        anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
    }
}
