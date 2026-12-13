// 하는 일: 체크 상자예요.
// 부르는 곳: welcome과 winengine의 QML.
import QtQuick
import DelayUI

// Checkbox (18 px, accent fill when checked) or radio (round) with an optional label.
Item {
    id: root
    property bool checked: false
    property bool radio: false
    property string text: ""
    signal toggled(bool on)
    implicitWidth: box.width + (text ? lbl.implicitWidth + 10 : 0)
    implicitHeight: Math.max(18, lbl.implicitHeight)
    function flip() { if (root.radio && root.checked) return; root.checked = !root.checked; root.toggled(root.checked) }
    activeFocusOnTab: true
    onActiveFocusChanged: Theme.focusRing(box, activeFocus)
    Keys.onPressed: (e) => {
        if (e.key === Qt.Key_Space || e.key === Qt.Key_Return || e.key === Qt.Key_Enter) { root.flip(); e.accepted = true }
        else if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) { Theme.focusStep(root, e.key === Qt.Key_Down); e.accepted = true }
    }
    Rectangle {
        id: box
        width: 18; height: 18
        radius: root.radio ? 9 : 5
        anchors.verticalCenter: parent.verticalCenter
        color: root.checked && !root.radio ? Theme.accent : "transparent"
        border.width: root.checked ? (root.radio ? 5 : 0) : 1.5
        border.color: root.checked ? Theme.accent : Theme.toggleOffKnob
        SIcon { visible: root.checked && !root.radio; anchors.centerIn: parent; name: "g:check"; size: 12; tint: Theme.textOnAccent }
    }
    SText { id: lbl; text: root.text; x: box.width + 10; anchors.verticalCenter: parent.verticalCenter; visible: text !== "" }
    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor
        onClicked: root.flip() }
}
