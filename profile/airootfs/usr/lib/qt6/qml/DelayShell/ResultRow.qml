// 하는 일: 검색 결과 한 줄이에요 (아이콘, 제목, 설명). 내용이 바뀌면 그 자리에서 살짝 움직이며 바뀌어요.
// 부르는 곳: plasmoids/org.delayos.start/contents/ui/StartPanel.qml, plasmoids/org.delayos.commandbar/contents/ui/CommandBar.qml.
import QtQuick
import org.kde.kirigami as Kirigami
import DelayUI

// One search result (§4.3 Start: 56 px rows / §5 Command bar: 52 px rows).
// The rows are slots that stay while the query changes (the lists keep a fixed number of them); a slot whose
// result changes swaps its content in place: the new text and icon are there in the frame of the key, and
// settle from 45 % opacity and 5 px lower (opacity + translation of one layer, swapMs). A slot that comes
// into view does the same after `delay` (a short cascade down the list).
Rectangle {
    id: row
    property string title
    property string subtitle
    property var icon                // app icon (name, QIcon or url); used when glyph is empty
    property string glyph            // answer glyph name -> dark tile with accent glyph
    property bool selected: false
    // the list draws one selection that slides between rows (Start, command bar): the row then only marks
    // the selected state with its ↵ glyph, which is there in the first frame
    property bool selectionDrawn: false
    property int tileSize: 36
    property int iconSize: 36
    property int leftPad: 12
    property int delay: 0            // ms before the motion starts when an empty slot fills (cascade down the list)
    signal clicked()
    signal hovered()

    implicitHeight: 56
    radius: Theme.rMd
    // (hover is a plain colour change: an extra layer per row cost key -> frame time)
    // 주의(성능): 이걸 바꾸면 느려져요 — hover 는 색만 바꿔요. 줄마다 레이어를 하나씩 더 두면 키 → 프레임 시간이 늘어요
    color: selected && !selectionDrawn ? Theme.accentSoft : (mouse.containsMouse && !selected ? Theme.hover : "transparent")

    // content changed in place: play the swap (never on the first build of the row, never with motion 0)
    readonly property string contentKey: title + "\u0001" + subtitle + "\u0001" + glyph
    property bool _built: false
    property bool _filled: false
    Component.onCompleted: { _built = true; _filled = title !== "" }
    onContentKeyChanged: {
        const appearing = !_filled
        _filled = title !== ""
        if (_built && _filled) swap(appearing ? delay : 0)
    }
    function swap(after) {
        if (Theme.motion <= 0) return
        swapAnim.stop()
        content.opacity = 0.45
        shift.y = 5
        wait.duration = after
        swapAnim.start()
    }
    SequentialAnimation {
        id: swapAnim
        PauseAnimation { id: wait; duration: 0 }
        ParallelAnimation {
            NumberAnimation { target: content; property: "opacity"; to: 1; duration: Theme.swapMs; easing.type: Easing.OutCubic }
            NumberAnimation { target: shift; property: "y"; to: 0; duration: Theme.swapMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeOut }
        }
    }

    Item {
        id: content
        anchors.fill: parent
        transform: Translate { id: shift }

        Item {
            id: tile
            width: row.tileSize
            height: row.tileSize
            anchors.left: parent.left
            anchors.leftMargin: row.leftPad
            anchors.verticalCenter: parent.verticalCenter
            Rectangle {
                anchors.fill: parent
                visible: row.glyph !== ""
                radius: Theme.rSm
                color: Theme.dark ? "#3A3A3F" : "#E4E6EA"
            }
            Glyph {
                visible: row.glyph !== ""
                anchors.centerIn: parent
                name: row.glyph
                size: 16
                color: Theme.accent
            }
            Kirigami.Icon {
                visible: row.glyph === ""
                anchors.centerIn: parent
                width: row.iconSize
                height: row.iconSize
                source: row.icon || "application-x-executable"
            }
        }
        Column {
            anchors.left: tile.right
            anchors.leftMargin: 12
            anchors.right: enter.left
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Text {
                width: parent.width
                text: row.title
                elide: Text.ElideRight
                font.family: Theme.font
                font.pixelSize: 14
                font.weight: Font.DemiBold
                color: Theme.text1
                textFormat: Text.PlainText
            }
            Text {
                width: parent.width
                visible: text !== ""
                text: row.subtitle
                elide: Text.ElideRight
                font.family: Theme.font
                font.pixelSize: 12
                color: Theme.text2
                textFormat: Text.PlainText
            }
        }
        Glyph {
            id: enter
            name: "corner-down-left"
            size: 16
            color: Theme.text2
            visible: row.selected
            anchors.right: parent.right
            anchors.rightMargin: 18
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        onClicked: row.clicked()
        // only a real pointer move selects the row (not results scrolling under a resting cursor)
        property point last: Qt.point(-1, -1)
        onExited: last = Qt.point(-1, -1)
        onPositionChanged: mouse => {
            const p = mapToGlobal(mouse.x, mouse.y)
            if (last.x >= 0 && (p.x !== last.x || p.y !== last.y))
                row.hovered()
            last = p
        }
    }
}
