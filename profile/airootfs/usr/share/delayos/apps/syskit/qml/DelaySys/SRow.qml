// 하는 일: 설정 항목 한 줄이에요. 왼쪽에 아이콘과 제목, 오른쪽에 스위치나 버튼을 놓아요.
// 부르는 곳: 시스템 앱 QML 거의 전부. 설정 페이지는 settings/qml/controls/의 같은 이름 파일을 대신 써요.
import QtQuick
import QtQuick.Layouts
import DelayUI

// Setting row (§8.1): 58 px card, icon tile 30, title 13, subtitle 11.5, control on the right.
Rectangle {
    id: root
    property string icon: ""
    property string appIcon: ""      // full-colour app icon instead of the tile
    property color iconColor: Theme.text2
    property string title: ""
    property string subtitle: ""
    property bool chevron: false
    property bool clickable: chevron
    property string key: ""          // search highlight key
    property bool flat: false        // no card fill (inside expanders)
    property alias control: slot.data
    default property alias content: slot.data
    property int topRadius: Theme.rMd
    signal clicked()
    Layout.fillWidth: true
    implicitHeight: Math.max(58, txt.implicitHeight + 24)
    radius: Theme.rMd
    color: flat ? "transparent" : ((clickable && ma.containsMouse) ? Theme.cardHover : Theme.card)
    border.width: Theme.dark ? 0 : (flat ? 0 : 1)
    border.color: "#E9E9EC"
    opacity: enabled ? 1 : 0.5
    // keyboard: a clickable row is a Tab stop (Space / Enter open it, ↑ ↓ go on)
    activeFocusOnTab: clickable
    onActiveFocusChanged: Theme.focusRing(root, activeFocus)
    Keys.onPressed: (e) => {
        if (Theme.isActivate(e)) { root.clicked(); e.accepted = true }
        else if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) { Theme.focusStep(root, e.key === Qt.Key_Down); e.accepted = true }
    }
    // search hit flash
    Rectangle {
        id: flash
        anchors.fill: parent; radius: parent.radius
        color: "transparent"; border.width: 1.5; border.color: Theme.accent; opacity: 0
        SequentialAnimation on opacity {
            id: flashAnim; running: false
            NumberAnimation { to: 1; duration: Theme.ms(150) }
            PauseAnimation { duration: 1400 }
            NumberAnimation { to: 0; duration: Theme.ms(500) }
        }
    }
    function highlight() { flashAnim.restart() }

    MouseArea { id: ma; anchors.fill: parent; hoverEnabled: root.clickable; enabled: root.clickable; cursorShape: Qt.PointingHandCursor; onClicked: root.clicked() }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 16
        spacing: 12
        STile { visible: root.icon !== "" && root.appIcon === ""; icon: root.icon; glyph: root.iconColor; size: 30 }
        SAppIcon { visible: root.appIcon !== ""; source: root.appIcon; size: 30 }
        ColumnLayout {
            id: txt
            Layout.fillWidth: true
            spacing: 1
            SText { Layout.fillWidth: true; text: root.title }
            SText { Layout.fillWidth: true; role: "sub"; text: root.subtitle; visible: text !== ""; wrapMode: Text.Wrap; maximumLineCount: 2 }
        }
        Item {
            id: slot
            implicitWidth: childrenRect.width
            implicitHeight: childrenRect.height
            Layout.alignment: Qt.AlignVCenter | Qt.AlignRight
            Layout.preferredWidth: childrenRect.width
            Layout.preferredHeight: childrenRect.height
        }
        SIcon { visible: root.chevron; name: "arrow-right"; size: 12; tint: Theme.text2 }
    }
}
