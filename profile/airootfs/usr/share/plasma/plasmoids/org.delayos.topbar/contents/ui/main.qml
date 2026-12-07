// 하는 일: 상단 바의 왼쪽 절반이에요 (로고 단추 + 지금 쓰는 앱 이름).
// 부르는 곳: plasmashell 이 패널 위젯으로 불러요 (layout-templates 의 topbar 가 넣어요).
import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import org.kde.kirigami as Kirigami
import org.kde.taskmanager as TaskManager
import org.delayos.shell
import DelayUI

// Left half of the DelayOS top bar (ui-spec 3.1): logo button (opens Start) + active app name.
// Fills the remaining width of the top panel, so no panel spacer is needed.
PlasmoidItem {
    id: root
    preferredRepresentation: fullRepresentation
    Plasmoid.backgroundHints: PlasmaCore.Types.NoBackground
    Plasmoid.constraintHints: Plasmoid.CanFillArea
    Layout.fillWidth: true
    Layout.fillHeight: true
    Layout.minimumWidth: 120

    readonly property bool dark: Kirigami.Theme.backgroundColor.hslLightness < 0.5
    // KDE animation speed -> DelayOS motion (same binding as the dock: either bar may be the only one)
    Binding { target: Theme; property: "motion"; value: Kirigami.Units.longDuration <= 1 ? 0 : Math.min(2, Kirigami.Units.longDuration / 50) }

    TaskManager.TasksModel {
        id: tasks
        groupMode: TaskManager.TasksModel.GroupDisabled
        filterByVirtualDesktop: false
        filterByActivity: false
        filterByScreen: false
    }
    property int rev: 0
    Connections {
        target: tasks
        function onActiveTaskChanged() { root.rev++ }
        // 바뀐 줄 범위에 지금 활성 창이 들어 있을 때만 앱 이름을 다시 읽어요
        function onDataChanged(tl, br, roles) { if (tasks.activeTask.valid && tl.row <= tasks.activeTask.row && br.row >= tasks.activeTask.row) root.rev++ }
    }
    readonly property string appName: {
        rev
        var t = tasks.activeTask
        if (!t || !t.valid) return Tr.t("바탕 화면")
        var appId = tasks.data(t, TaskManager.AbstractTasksModel.AppId)
        var url = tasks.data(t, TaskManager.AbstractTasksModel.LauncherUrlWithoutIcon)
        if (Apps.isWindowsApp(appId, url)) return Tr.t("Windows 앱")
        var n = tasks.data(t, TaskManager.AbstractTasksModel.AppName)
        if (!n) n = tasks.data(t, Qt.DisplayRole)
        return n ? n : Tr.t("바탕 화면")
    }

    Activator { id: act; containment: Plasmoid.containment }

    fullRepresentation: Item {
        id: full
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumWidth: 120

        // positions are measured from the panel's left edge (the containment adds its own margin)
        readonly property real sceneX: { width; return mapToItem(null, 0, 0).x }
        readonly property real sceneY: { height; return mapToItem(null, 0, 0).y }
        // Delay Light: the accent light edge along the bottom of the whole top bar (solid surface, no glass)
        Item {
            x: -full.sceneX; y: -full.sceneY
            width: full.Window.width; height: full.Window.height
            SLight { radius: 0; atBottom: true }
        }
        // right-click on the empty area of the top bar: a small DelayOS menu instead of Plasma's panel menu
        BarContextArea { anchors.fill: parent }
        // logo: 16 px, centre x = 27
        Rectangle {
            id: logoBtn
            width: 28; height: 22
            x: 27 - width / 2 - parent.sceneX
            anchors.verticalCenter: parent.verticalCenter
            radius: Theme.rSm
            color: logoMouse.pressed ? (root.dark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(0, 0, 0, 0.12)) : (logoMouse.containsMouse ? (root.dark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.07)) : "transparent")
            Logo { anchors.centerIn: parent; size: 16 }
            MouseArea {
                id: logoMouse
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: (m) => act.toggle(m.button === Qt.RightButton ? "winx" : "start", logoBtn)
            }
        }
        Text {
            id: appLabel
            x: 48 - parent.sceneX
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - 8
            elide: Text.ElideRight
            text: root.appName
            // the new name fades in from a small shift when the active app changes (the text itself is
            // swapped in the same frame; only opacity and a translation are animated)
            transform: Translate { id: nameShift; x: 0 }
            onTextChanged: if (Theme.motion > 0) nameIn.restart()
            ParallelAnimation {
                id: nameIn
                NumberAnimation { target: appLabel; property: "opacity"; from: 0.25; to: 1; duration: Theme.ms(160); easing.type: Easing.OutCubic }
                NumberAnimation { target: nameShift; property: "x"; from: -6; to: 0; duration: Theme.ms(160); easing.type: Easing.OutCubic }
            }
            font.family: Theme.font
            font.pixelSize: Theme.fsBody
            font.weight: Font.Medium
            color: root.dark ? "#BDBDC3" : "#1F1F23"
        }
    }
}
