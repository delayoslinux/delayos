import QtQuick
import DelayUI
import DelaySys

// Text tabs with a short accent bar under the chosen one (Store: 앱 categories, 게임 categories, 리눅스 배포판).
// model: [{ id, label, count? }]. Wraps onto a second line when the window is narrow.
Flow {
    id: ts
    property var model: []
    property string current: ""
    signal picked(string id)
    spacing: 4
    Repeater {
        model: ts.model
        Item {
            id: tab
            readonly property bool sel: ts.current === modelData.id
            width: tabRow.implicitWidth + 24; height: 38
            Rectangle {
                anchors.fill: parent; anchors.bottomMargin: 4; radius: Theme.rSm
                color: tma.pressed ? Theme.pressed : tma.containsMouse ? Theme.hover : "transparent"
            }
            Row {
                id: tabRow
                anchors.horizontalCenter: parent.horizontalCenter; y: 8; spacing: 6
                SText { text: modelData.label; font.pixelSize: 13; font.weight: tab.sel ? Font.DemiBold : Font.Normal
                        color: tab.sel ? Theme.text1 : Theme.text2 }
                SText { visible: modelData.count !== undefined && modelData.count > 0; text: modelData.count !== undefined ? modelData.count : ""
                        role: "sub"; font.pixelSize: 11; anchors.baseline: parent.children[0].baseline }
            }
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom
                width: tab.sel ? Math.max(16, tabRow.implicitWidth - 8) : 0; height: 3; radius: 1.5
                color: Theme.accent
                Behavior on width { NumberAnimation { duration: Theme.fastMs; easing.type: Easing.OutCubic } }
            }
            MouseArea {
                id: tma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(tab, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, tma)
                onClicked: ts.picked(modelData.id)
            }
        }
    }
}
