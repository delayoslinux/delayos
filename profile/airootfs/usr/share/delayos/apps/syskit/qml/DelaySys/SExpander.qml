// 하는 일: 누르면 아래로 펼쳐지는 접이식 줄이에요.
// 부르는 곳: delaystrap과 store의 QML. 설정 페이지는 settings/qml/controls/의 같은 이름 파일을 대신 써요.
import QtQuick
import QtQuick.Layouts
import DelayUI

// Expandable card: a row header with ^/˅ and a body that shares the card background.
Rectangle {
    id: root
    property string icon: ""
    property color iconColor: Theme.text2
    property string title: ""
    property string subtitle: ""
    property bool expanded: true
    property string key: ""
    property alias trailing: trail.data
    default property alias body: bodyCol.data
    property int bodyPadding: 16
    function highlight() { head.highlight() }
    Layout.fillWidth: true
    radius: Theme.rMd
    SLight { z: 0; radius: root.radius }
    color: Theme.card
    border.width: Theme.dark ? 0 : 1
    border.color: "#E9E9EC"
    implicitHeight: head.height + (expanded ? bodyCol.implicitHeight + bodyPadding * 2 + 1 : 0)
    clip: true
    // opening: the card makes room at once (no animated height), the body fades in and slides 8 px down into
    // place (opacity + translation), like the 설정 expander
    onExpandedChanged: if (expanded && Theme.motion > 0) { bodyCol.opacity = 0.35; bodySlide.y = -8; Theme.startAfterFrame(bodyCol, openAnim) }
    ParallelAnimation {
        id: openAnim
        NumberAnimation { target: bodyCol; property: "opacity"; to: 1; duration: Theme.ms(170); easing.type: Easing.OutCubic }
        NumberAnimation { target: bodySlide; property: "y"; to: 0; duration: Theme.ms(190); easing.type: Easing.OutCubic }
    }
    SRow {
        id: head
        width: parent.width
        icon: root.icon; iconColor: root.iconColor
        title: root.title; subtitle: root.subtitle
        clickable: true
        color: "transparent"
        border.width: 0
        onClicked: root.expanded = !root.expanded
        Row {
            spacing: 14
            Item { id: trail; width: childrenRect.width; height: childrenRect.height; anchors.verticalCenter: parent.verticalCenter }
            SIcon { name: "arrow-up"; size: 12; anchors.verticalCenter: parent.verticalCenter
            rotation: root.expanded ? 0 : 180; Behavior on rotation { NumberAnimation { duration: Theme.ms(130); easing.type: Easing.OutCubic } } }
        }
    }
    Rectangle { visible: root.expanded; y: head.height; width: parent.width; height: 1; color: Theme.dark ? Qt.rgba(1,1,1,0.04) : "#EAEAED" }
    ColumnLayout {
        id: bodyCol
        visible: root.expanded
        transform: Translate { id: bodySlide }
        y: head.height + 1 + root.bodyPadding
        x: root.bodyPadding
        width: parent.width - root.bodyPadding * 2
        spacing: 8
    }
}
