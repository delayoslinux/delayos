// 하는 일: 알약 모양 고르기 버튼 줄이에요 (분류 고르기, 배포판 고르기).
// 부르는 곳: store/qml/main.qml, GamesPage.qml, LinuxPage.qml
import QtQuick
import DelayUI
import DelaySys

// Pill chips (Store: 홈 categories, 앱 categories, 게임 categories, 리눅스 배포판). The chosen one is an accent
// gradient pill with Delay Light around it; the others are solid card pills.
// model: [{ id, label, count?, icon?, tone? }]. Wraps onto further lines when the window is narrow.
Flow {
    id: ts
    property var model: []
    property string current: ""
    signal picked(string id)
    spacing: 8
    Repeater {
        model: ts.model
        Rectangle {
            id: tab
            readonly property bool sel: ts.current === modelData.id
            readonly property color tone: modelData.tone || Theme.accent
            width: tabRow.implicitWidth + 30; height: 34
            radius: height / 2
            color: sel ? "transparent" : tma.pressed ? Theme.card2 : tma.containsMouse ? Theme.cardHover : Theme.card
            border.width: sel ? 0 : 1; border.color: Theme.rim
            gradient: sel ? selGrad : null
            Gradient { id: selGrad; orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Qt.darker(Theme.accent, 1.45) } GradientStop { position: 1; color: Theme.accent } }
            SLight { radius: tab.radius; lit: tab.sel || tma.containsMouse; edge: false; strength: tab.sel ? 0.7 : 0.45 }
            Row {
                id: tabRow
                anchors.centerIn: parent; spacing: 7
                SIcon { visible: !!modelData.icon; name: modelData.icon || ""; size: 14; anchors.verticalCenter: parent.verticalCenter
                        tint: tab.sel ? "white" : Theme.dark ? Qt.lighter(tab.tone, 1.3) : Qt.darker(tab.tone, 1.1) }
                SText { text: modelData.label; font.pixelSize: 13; font.weight: tab.sel ? Font.DemiBold : Font.Normal
                        color: tab.sel ? "white" : Theme.text1; anchors.verticalCenter: parent.verticalCenter }
                SText { visible: modelData.count !== undefined && modelData.count > 0; text: modelData.count !== undefined ? modelData.count : ""
                        font.pixelSize: 11; color: tab.sel ? Qt.rgba(1, 1, 1, 0.75) : Theme.text3; anchors.verticalCenter: parent.verticalCenter }
            }
            MouseArea {
                id: tma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(tab, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, tma)
                onClicked: ts.picked(modelData.id)
            }
        }
    }
}
