// 하는 일: 메뉴의 한 줄(아이콘 + 글자)이에요. separator: true 면 구분선을 그려요.
// 부르는 곳: DelayShell/PowerMenu.qml, plasmoids/org.delayos.winx/contents/ui/main.qml.
import QtQuick
import DelayUI

// Row of a glass menu (Win+X §7.3, power menus). separator: true draws a 1 px line instead.
Item {
    id: item
    property string text
    property string glyph
    property bool submenu: false
    property bool separator: false
    property bool forceHighlight: false
    property bool keyHighlight: false       // MenuNav.js (↑/↓ in the menu)
    // the menu draws the keyboard highlight as one pill that slides between rows (MenuKeyHighlight); the
    // row marks it at once with an accent glyph, so the first frame after the key already shows the target
    property bool keySlides: true
    readonly property bool highlighted: mouse.containsMouse || forceHighlight || (keyHighlight && !keySlides)
    signal triggered()

    property int rowHeight: 32
    implicitHeight: separator ? 9 : rowHeight
    height: implicitHeight
    width: parent ? parent.width : 200

    Rectangle {
        visible: item.separator
        anchors.verticalCenter: parent.verticalCenter
        x: 10
        width: parent.width - 20
        height: 1
        color: Theme.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.08)
    }
    Rectangle {
        visible: !item.separator
        anchors.fill: parent
        anchors.leftMargin: 4
        anchors.rightMargin: 4
        radius: Theme.rSm
        color: Theme.hoverStrong
        // hover highlight: on in the frame after the pointer arrives, fades out when it leaves
        opacity: item.highlighted ? 1 : 0
        Behavior on opacity { id: hl; NumberAnimation { duration: hl.targetValue > 0 ? 0 : Theme.fastMs; easing.type: Easing.OutCubic } }
    }
    Glyph {
        id: g
        visible: !item.separator && item.glyph !== ""
        name: item.glyph
        size: 14
        color: item.keyHighlight ? Theme.accentText : Theme.text2
        anchors.left: parent.left
        anchors.leftMargin: 14
        anchors.verticalCenter: parent.verticalCenter
    }
    Text {
        visible: !item.separator
        anchors.left: g.visible ? g.right : parent.left
        anchors.leftMargin: g.visible ? 10 : 14
        anchors.right: chev.left
        anchors.verticalCenter: parent.verticalCenter
        text: item.text
        elide: Text.ElideRight
        font.family: Theme.font
        font.pixelSize: 13
        color: Theme.text1
    }
    Glyph {
        id: chev
        visible: !item.separator && item.submenu
        name: "chevron-right"
        size: 12
        color: Theme.text2
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        enabled: !item.separator
        hoverEnabled: true
        onClicked: item.triggered()
    }
}
