// 하는 일: 카드 모양 바탕이에요 (hover, 선택 표시).
// 부르는 곳: `import DelayUI` 로 써요. 파일 앱(apps/files/qml/HomePage.qml), DelayUI/TRow.qml.
import QtQuick
import DelayUI

// Card surface: `card` #2A2A2E, radius 8. hoverable → #323236 on hover; clickable emits clicked().
// selected → 1 px accent-border + slightly lighter fill.
Rectangle {
    id: root
    property bool hoverable: false
    property bool clickable: false
    property bool selected: false
    readonly property bool hovered: ma.containsMouse
    signal clicked(var mouse)
    signal rightClicked(var mouse)
    signal doubleClicked(var mouse)

    radius: Theme.rCard
    // Delay Light: the light edge, and the glow while pointed at or chosen
    SLight { radius: root.radius; lit: root.selected || ((root.hoverable || root.clickable) && ma.containsMouse); strength: root.selected ? 0.7 : 1 }
    color: selected ? Theme.cardHover : ((hoverable || clickable) && ma.containsMouse ? Theme.cardHover : Theme.card)
    border.width: selected ? 1 : 0
    border.color: Theme.accentBorder

    MouseArea {
        id: ma
        anchors.fill: parent
        z: -1
        enabled: root.hoverable || root.clickable
        hoverEnabled: enabled
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: root.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: (m) => m.button === Qt.RightButton ? root.rightClicked(m) : root.clicked(m)
        onDoubleClicked: (m) => root.doubleClicked(m)
    }
}
