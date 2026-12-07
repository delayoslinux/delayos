// 하는 일: 설정 앱 전용 버튼이에요. DelaySys의 SButton과 이름과 모양이 같고, 더 가볍게 만든 것이에요.
// 부르는 곳: 설정 페이지들(qml/pages/*.qml)과 controls/SDialog.qml. 페이지가 "../controls" 를 마지막에 import 해서 이 파일이 쓰여요.
import QtQuick
import DelayUI
import DelaySys
import "."

// Settings version of DelaySys SButton (same look and API): the icon (a theme icon item) and the busy
// spinner are only made when they are shown; most Settings buttons have neither.
// kind: "ghost" (default, rgba white 8%), "accent", "danger", "link"
Rectangle {
    id: root
    property string text: ""
    property string icon: ""
    property string kind: "ghost"
    property bool busy: false
    property real fontSize: 12.5
    signal clicked()
    implicitHeight: 28
    implicitWidth: Math.max(60, row.implicitWidth + 24)
    radius: height / 2
    opacity: enabled ? 1 : 0.45
    // keyboard: Tab / ↑ ↓ reach it, Space / Enter press it (ring: Theme.focusRing)
    activeFocusOnTab: true             // (hidden and disabled items are skipped by the focus chain)
    onActiveFocusChanged: Theme.focusRing(root, activeFocus)
    Keys.onPressed: (e) => {
        if (Theme.isActivate(e)) { if (!root.busy) root.clicked(); e.accepted = true }
        else if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) { Theme.focusStep(root, e.key === Qt.Key_Down); e.accepted = true }
    }
    color: kind === "accent" ? (ma.pressed ? Qt.darker(Theme.accent, 1.15) : ma.containsMouse ? Qt.lighter(Theme.accent, 1.08) : Theme.accent)
         : kind === "danger" ? (ma.containsMouse ? "#D4402F" : Theme.danger)
         : kind === "link" ? "transparent"
         : (Theme.dark ? Qt.rgba(1,1,1, ma.containsMouse ? 0.13 : 0.08) : Qt.rgba(0,0,0, ma.containsMouse ? 0.09 : 0.05))
    readonly property color fg: kind === "accent" ? Theme.textOnAccent : kind === "danger" ? "#FFFFFF" : kind === "link" ? Theme.accent : Theme.text1
    // 주의(성능): 이걸 바꾸면 느려져요 — 아이콘과 돌아가는 표시는 보일 때만 만들어요(Loader). 버튼 대부분은 둘 다 안 써요.
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 6
        Loader {
            active: root.busy; visible: active
            anchors.verticalCenter: parent.verticalCenter
            sourceComponent: SSpinner { size: 12; color: root.fg; running: root.busy }
        }
        Loader {
            active: root.icon !== "" && !root.busy; visible: active
            anchors.verticalCenter: parent.verticalCenter
            sourceComponent: SIcon { name: root.icon; size: 13; tint: root.fg }
        }
        SText { text: root.text; color: root.fg; font.pixelSize: root.fontSize; font.weight: root.kind === "accent" ? Font.DemiBold : Font.Medium; anchors.verticalCenter: parent.verticalCenter }
    }
    MouseArea { id: ma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: if (root.enabled && !root.busy) root.clicked() }
}
