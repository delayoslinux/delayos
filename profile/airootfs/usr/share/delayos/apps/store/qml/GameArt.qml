// 하는 일: 게임 그림 한 장을 그려요 (배너 + 제목 로고, 없으면 포스터나 Steam 그림, 그것도 없으면 색 타일).
// 부르는 곳: store/qml/GameCard.qml, GamesPage.qml
import QtQuick
import QtQuick.Window
import DelayUI
import DelaySys

// A game's picture (게임 cards, the game panel): its own banner (hero, shipped in /usr/share/delayos/store/games)
// with its title logo laid over the bottom left on a soft shade; without a banner its poster (cover) cropped,
// then Steam's header picture (loaded at run time), then a genre-coloured tile with the first letter.
// Images are decoded in the image thread at the size drawn. maskColor: the colour around it (rounds the corners
// without an effect layer).
Item {
    id: art
    property var game: ({})
    property real radius: Theme.rSm
    property color maskColor: Theme.card
    property real logoScale: 1
    readonly property string pic: game.hero ? game.hero : game.cover ? game.cover : ""
    readonly property bool ready: img.status === Image.Ready || web.status === Image.Ready

    Rectangle {
        id: tile
        anchors.fill: parent
        radius: art.radius
        visible: !art.ready
        readonly property string c0: {
            var c = art.game.cats || [], g = ["fps", "moba", "rpg", "action", "sim", "racing", "indie"]
            for (var i = 0; i < c.length; i++) if (g.indexOf(c[i]) >= 0) return c[i]
            return c.length ? c[c.length - 1] : ""
        }
        readonly property var pal: ({ fps: ["#E0464E", "#6B2430"], moba: ["#6B5BD6", "#2B2560"], rpg: ["#1E9E9A", "#123E44"], racing: ["#F07A2E", "#5A2A12"],
                                      action: ["#D0583A", "#4A1E16"], sim: ["#3F8FD0", "#16324A"],
                                      indie: ["#2FA66A", "#143A26"], korea: ["#4D6BFE", "#1C2A66"], free: ["#2D8CD8", "#123450"] })[c0] || ["#5A5F6B", "#26282E"]
        gradient: Gradient { orientation: Gradient.Horizontal; GradientStop { position: 0; color: tile.pal[1] } GradientStop { position: 1; color: tile.pal[0] } }
        SIcon { x: 10; y: 10; name: "g:gamepad"; size: 16; tint: Qt.rgba(1, 1, 1, 0.55) }
        SText { anchors.centerIn: parent; text: (art.game.nameKo || "").substr(0, 1); color: Qt.rgba(1, 1, 1, 0.92); font.pixelSize: Math.round(art.height * 0.4); font.weight: Font.Bold }
    }
    // 주의(성능): 이걸 바꾸면 느려져요 — 그림은 다른 스레드에서, 그려질 크기로만 읽어요 (asynchronous, sourceSize)
    Image {
        id: img
        anchors.fill: parent
        visible: status === Image.Ready
        source: art.pic ? "file://" + art.pic : ""
        sourceSize: Qt.size(Math.ceil(art.width * (Screen.devicePixelRatio || 1)), 0)
        asynchronous: true
        fillMode: Image.PreserveAspectCrop
        // a poster shows its upper part (titles and faces sit there); a banner its middle
        verticalAlignment: art.game.hero ? Image.AlignVCenter : Image.AlignTop
    }
    Image {
        id: web
        anchors.fill: parent
        visible: !art.pic && status === Image.Ready
        source: !art.pic ? (art.game.image || "") : ""
        sourceSize: Qt.size(460, 215)
        asynchronous: true
        fillMode: Image.PreserveAspectCrop
    }
    // the title logo over a shade at the bottom (only on the game's own banner)
    Rectangle {
        visible: logo.visible
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        height: parent.height * 0.7
        gradient: Gradient {
            GradientStop { position: 0; color: "transparent" }
            GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.62) }
        }
    }
    Image {
        id: logo
        visible: !!art.game.hero && status === Image.Ready && img.status === Image.Ready
        source: art.game.hero && art.game.logo ? "file://" + art.game.logo : ""
        x: Math.round(art.width * 0.05)
        anchors.bottom: parent.bottom; anchors.bottomMargin: Math.round(art.height * 0.08)
        width: Math.round(art.width * 0.5 * art.logoScale); height: Math.round(art.height * 0.42 * art.logoScale)
        sourceSize: Qt.size(Math.ceil(width * (Screen.devicePixelRatio || 1)), Math.ceil(height * (Screen.devicePixelRatio || 1)))
        asynchronous: true
        fillMode: Image.PreserveAspectFit
        horizontalAlignment: Image.AlignLeft; verticalAlignment: Image.AlignBottom
    }
    // rounds the corners without an effect layer
    Rectangle { anchors.fill: parent; anchors.margins: -3; radius: art.radius + 3; color: "transparent"; border.width: 3; border.color: art.maskColor }
}
