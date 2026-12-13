// 하는 일: 시스템 앱의 기본 버튼이에요. 강조색 버튼, 아이콘, 바쁨(빙글빙글) 표시를 지원해요.
// 부르는 곳: 시스템 앱 QML 거의 전부. 설정 페이지는 settings/qml/controls/의 같은 이름 파일을 대신 써요.
import QtQuick
import DelayUI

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
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 6
        // 주의(성능): 이걸 바꾸면 느려져요 — 스피너는 바쁠 때만 만들어요. 늘 만들어 두면 버튼 하나의 비용이 크게 늘어요.
        // built only while busy: a spinner (Canvas + animation) per button was most of a button's cost, and
        // the Store builds one button per card
        Loader {
            active: root.busy; visible: root.busy
            anchors.verticalCenter: parent.verticalCenter
            sourceComponent: SSpinner { size: 12; color: root.fg; running: root.busy }
        }
        SIcon { visible: root.icon !== "" && !root.busy; name: root.icon; size: 13; tint: root.fg; anchors.verticalCenter: parent.verticalCenter }
        SText { text: root.text; color: root.fg; font.pixelSize: root.fontSize; font.weight: root.kind === "accent" ? Font.DemiBold : Font.Medium; anchors.verticalCenter: parent.verticalCenter }
    }
    MouseArea { id: ma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: if (root.enabled && !root.busy) root.clicked() }
}
