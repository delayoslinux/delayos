import QtQuick
import DelayUI
import DelaySys

// Game tile of the Store (게임, Windows 앱, search): the header picture inset in the tile (Steam's public header
// image, loaded at run time; a genre-coloured tile with the first letter when there is none or the PC is
// offline), Korean name, publisher, the honest platform badge (+ 설치됨), and one pill-shaped action whose
// progress fills it from the left.
Rectangle {
    id: card
    property var game: ({})
    readonly property var act: game.act || ({})
    readonly property var job: gstore.job(game)
    readonly property bool working: job !== undefined
    readonly property real frac: job && job.frac > 0 ? Math.min(1, job.frac) : 0
    signal open()
    // (GamesPage builds only the cards of the rows near the visible part and hands them along while it scrolls,
    // so a card's header picture is fetched only when the card is near the view)
    width: 225; height: 256
    radius: Theme.rMd
    color: ma.pressed ? Theme.card2 : ma.containsMouse ? Theme.cardHover : Theme.card
    border.width: 1; border.color: Theme.rim

    component Badge: Rectangle {
        property string label: ""
        property color tone: Theme.success
        height: 20; radius: Theme.rXs
        width: bt.implicitWidth + 14
        color: Qt.rgba(tone.r, tone.g, tone.b, Theme.dark ? 0.18 : 0.14)
        SText { id: bt; anchors.centerIn: parent; text: parent.label; color: Theme.dark ? Qt.lighter(parent.tone, 1.25) : Qt.darker(parent.tone, 1.35); font.pixelSize: 11; font.weight: Font.DemiBold }
    }
    function tone(p) { return p === "native" ? Theme.success : p === "windows" ? "#9A5CD0" : "#8E8E95" }

    MouseArea { id: ma; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, ma); anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: card.open() }

    // header: 460x215 picture or the generic tile, inset 6 px
    Item {
        id: head
        x: 6; y: 6; width: parent.width - 12; height: Math.round(width * 215 / 460)
        Rectangle {
            id: tile
            anchors.fill: parent
            radius: Theme.rSm
            // generic tile (no third-party artwork is shipped): genre colour + the first letter of the name
            readonly property string c0: {
                var c = card.game.cats || [], g = ["fps", "moba", "rpg", "racing", "indie"]
                for (var i = 0; i < c.length; i++) if (g.indexOf(c[i]) >= 0) return c[i]
                return c.length ? c[c.length - 1] : ""
            }
            readonly property var pal: ({ fps: ["#E0464E", "#6B2430"], moba: ["#6B5BD6", "#2B2560"], rpg: ["#1E9E9A", "#123E44"], racing: ["#F07A2E", "#5A2A12"],
                                          indie: ["#2FA66A", "#143A26"], korea: ["#4D6BFE", "#1C2A66"], free: ["#2D8CD8", "#123450"] })[c0] || ["#5A5F6B", "#26282E"]
            gradient: Gradient { orientation: Gradient.Horizontal; GradientStop { position: 0; color: tile.pal[1] } GradientStop { position: 1; color: tile.pal[0] } }
            SIcon { x: 10; y: 10; name: "g:gamepad"; size: 16; tint: Qt.rgba(1, 1, 1, 0.55) }
            SText { anchors.centerIn: parent; visible: !pic.visible; text: (card.game.nameKo || "").substr(0, 1); color: Qt.rgba(1, 1, 1, 0.92); font.pixelSize: 40; font.weight: Font.Bold }
        }
        Image {
            id: pic
            anchors.fill: parent
            visible: status === Image.Ready
            source: card.game.image || ""
            sourceSize: Qt.size(460, 215)
            asynchronous: true
            fillMode: Image.PreserveAspectCrop
        }
        // rounds the picture's corners without an effect layer
        Rectangle { anchors.fill: parent; anchors.margins: -3; radius: Theme.rSm + 3; color: "transparent"; border.width: 3; border.color: card.color }
    }
    Column {
        x: 14; y: head.y + head.height + 10; width: parent.width - 28
        spacing: 3
        SText { width: parent.width; height: 20; text: card.game.nameKo || ""; font.pixelSize: 14; font.weight: Font.DemiBold; elide: Text.ElideRight }
        SText { width: parent.width; height: 16; text: (card.game.pub || "") + (card.game.free ? qsTr(" · 무료") : ""); role: "sub"; font.pixelSize: 11; elide: Text.ElideRight }
        Item { width: 1; height: 3 }
        Row {
            spacing: 5
            width: parent.width; clip: true        // (four badges can be wider than the card)
            Badge { label: card.game.badge || ""; tone: card.tone(card.game.platform) }
            // Lite without Proton: Steam's Windows games need it (GamesPage has the one-click install)
            Badge { visible: win.needProton && card.game.howType === "steam"; label: qsTr("Proton 권장"); tone: "#E0A030" }
            Badge { visible: card.game.verify === true; label: qsTr("확인 필요"); tone: "#E0A030" }
            Badge { visible: card.game.installed === true; label: qsTr("설치됨"); tone: Theme.accent }
        }
    }
    Item {
        x: 14; width: parent.width - 28; height: 32
        anchors.bottom: parent.bottom; anchors.bottomMargin: 14
        SButton {
            anchors.fill: parent
            visible: !card.working
            radius: height / 2
            enabled: gstore.busyId === "" && card.act.kind !== "none"
            kind: card.act.kind === "run" || card.act.kind === "dep" || card.act.kind === "flatpak" ? "accent" : "ghost"
            icon: card.act.icon || ""
            text: card.act.label || ""
            onClicked: gstore.act(card.game)
        }
        Rectangle {          // progress, only while this game's install runs: the pill fills from the left
            visible: card.working
            anchors.fill: parent; radius: height / 2; clip: true
            color: Theme.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05)
            border.width: 1; border.color: Theme.accentBorder
            Rectangle { visible: card.frac > 0; height: parent.height; radius: parent.radius; width: Math.max(parent.height, parent.width * card.frac); color: Theme.accentSoft }
            SText { anchors.centerIn: parent; width: parent.width - 16; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; font.pixelSize: 12; font.weight: Font.DemiBold
                text: (card.act.kind === "dep" ? card.act.dep.name + " " : "") + (card.frac > 0 ? qsTr("설치 중 %1%").arg(Math.round(card.frac * 100)) : (card.job ? (card.job.text || qsTr("대기 중")) : "")) }
        }
    }
}
