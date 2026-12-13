// 하는 일: 설정 한 줄(카드)이에요. 왼쪽에 아이콘과 제목/설명, 오른쪽에 스위치나 버튼 같은 조작 단추가 들어가요.
// 부르는 곳: 설정 페이지 25개 모두 (qml/pages/*.qml)와 controls/SExpander.qml.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "."

// Setting row: 58 px card, radius 8, icon tile 30 at 18 px, title 13 / subtitle 11.5 at 64 px, control at the right.
// Every page is mostly these rows, so a row is kept small: plain positioning instead of Row/ColumnLayout
// (no layout pass per row), and the parts most rows do not use are only made when asked for: the app
// icon, the chevron (Loader) and the search flash (created by highlight()). Same geometry as the layout
// version: tile at 18, text at 64 (18 without a tile), control right-aligned 16 px after the text,
// chevron 12 px after the control, 14 px (20 with a chevron) from the right edge.
Rectangle {
    id: root
    property string icon: ""
    property string appIcon: ""      // full-colour app icon instead of the tile
    property color iconColor: Theme.dark ? "#C9CCD3" : "#4A4F59"
    property string title: ""
    property string subtitle: ""
    property bool chevron: false
    property bool clickable: chevron
    property string key: ""          // search highlight key
    property bool flat: false        // no card fill (inside expanders)
    property alias control: slot.data
    default property alias content: slot.data
    property int topRadius: Theme.rMd
    readonly property bool hovered: clickable && ma.containsMouse
    signal clicked()
    Layout.fillWidth: true
    implicitHeight: Math.max(58, txt.implicitHeight + 18)
    radius: Theme.rMd
    color: flat ? "transparent" : (hovered ? (ma.pressed ? Theme.card : Theme.cardHover) : Theme.card)
    border.width: flat ? 0 : 1
    border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.035) : "#E9E9EC"
    opacity: enabled ? 1 : 0.5
    // keyboard: a clickable row is a Tab stop (Space / Enter open it, ↑ ↓ go on)
    activeFocusOnTab: clickable
    onActiveFocusChanged: Theme.focusRing(root, activeFocus)
    Keys.onPressed: (e) => {
        if (Theme.isActivate(e)) { root.clicked(); e.accepted = true }
        else if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) { Theme.focusStep(root, e.key === Qt.Key_Down); e.accepted = true }
    }
    Behavior on color { enabled: root.clickable; ColorAnimation { duration: (Theme.ms ? Theme.ms(80) : 80) } }

    // 주의(성능): 이걸 바꾸면 느려져요 — 줄 안은 Layout 없이 x, y로 직접 놓아요. 페이지가 거의 이 줄이라 Layout을 쓰면 여는 시간이 늘어요.
    readonly property bool _tile: icon !== "" || appIcon !== ""
    readonly property real _right: width - (chevron ? 20 : 14)
    readonly property real _slotRight: chevron ? _right - 24 : _right

    // search hit flash: made when a search result points here, removed when it has faded
    Component {
        id: flashComp
        Rectangle {
            id: flash
            anchors.fill: parent; radius: parent.radius
            color: "transparent"; border.width: 1.5; border.color: Theme.accent; opacity: 0
            SequentialAnimation on opacity {
                NumberAnimation { to: 1; duration: (Theme.ms ? Theme.ms(150) : 150) }
                PauseAnimation { duration: 1400 }
                NumberAnimation { to: 0; duration: (Theme.ms ? Theme.ms(500) : 500) }
                ScriptAction { script: flash.destroy() }
            }
        }
    }
    // 검색 결과로 왔을 때만 반짝이는 테두리를 그때 만들고, 다 사라지면 스스로 지워져요.
    function highlight() { flashComp.createObject(root) }

    MouseArea { id: ma; anchors.fill: parent; hoverEnabled: root.clickable; enabled: root.clickable; cursorShape: Qt.PointingHandCursor; onClicked: root.clicked() }

    STile {
        visible: root.icon !== "" && root.appIcon === ""
        x: 18; y: (root.height - 30) / 2
        icon: visible ? root.icon : ""; glyph: root.iconColor; size: 30
    }
    Loader {
        active: root.appIcon !== ""
        x: 18; y: (root.height - 30) / 2
        sourceComponent: SAppIcon { source: root.appIcon; size: 30 }
    }
    Column {
        id: txt
        x: root._tile ? 64 : 18
        y: (root.height - height) / 2
        width: Math.max(0, root._slotRight - slot.width - 16 - x)
        spacing: 1
        SText { width: parent.width; text: root.title }
        SText { width: parent.width; role: "sub"; text: root.subtitle; visible: text !== ""; wrapMode: Text.Wrap; maximumLineCount: 2 }
    }
    Item {
        id: slot
        x: root._slotRight - width
        y: (root.height - height) / 2
        width: childrenRect.width
        height: childrenRect.height
    }
    Loader {
        active: root.chevron
        x: root._right - 12; y: (root.height - 12) / 2
        sourceComponent: SIcon { name: Qt.resolvedUrl("../glyphs/chevron-right.svg"); size: 12; tint: Theme.text2 }
    }
}
