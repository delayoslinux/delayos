// 하는 일: 독의 앱 아이콘을 우클릭하면 뜨는 메뉴예요 (고정/해제, 제거, 항상 위에 표시, 창 닫기, 작업 끝내기).
// 부르는 곳: plasmoids/org.delayos.dock/contents/ui/main.qml (id: menu).
import QtQuick
import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import org.kde.kirigami as Kirigami
import org.kde.taskmanager as TaskManager
import org.delayos.shell
import DelayUI

// Dock right-click menu (ui-spec 3.2, [W 3:45.5]): about 242 px wide, glass-dark, radius Theme.rMd.
//   [icon] App name (Semibold) / 작업 표시줄에서 고정 해제 | 작업 표시줄에 고정 / 제거 / 항상 위에 표시 [✓] / 창 닫기 / 작업 끝내기
PlasmaCore.Dialog {
    id: dlg
    type: PlasmaCore.Dialog.PopupMenu
    flags: Qt.WindowStaysOnTopHint
    location: Plasmoid.location
    hideOnWindowDeactivate: true
    // the desktop-theme frame gives KWin the blur region and the shadow (glass, like the shell popups);
    // the tint and rim are drawn below
    backgroundHints: PlasmaCore.Dialog.StandardBackground
    visible: false

    property int row: -1
    property var mi: tasksModel.makeModelIndex(row)
    property int rev: 0
    readonly property string appName: { rev; return row < 0 ? "" : (tasksModel.data(mi, TaskManager.AbstractTasksModel.AppName) || tasksModel.data(mi, Qt.DisplayRole) || "") }
    readonly property var appIcon: { rev; return row < 0 ? "" : tasksModel.data(mi, Qt.DecorationRole) }
    readonly property string url: { rev; return row < 0 ? "" : (tasksModel.data(mi, TaskManager.AbstractTasksModel.LauncherUrlWithoutIcon) || "") + "" }
    readonly property bool pinned: { rev; tasksModel.launcherList; return url !== "" && tasksModel.launcherPosition(url) >= 0 }
    readonly property bool hasWindow: { rev; return row >= 0 && !tasksModel.data(mi, TaskManager.AbstractTasksModel.IsLauncher) }
    readonly property var windowIndex: { rev; return (row >= 0 && tasksModel.data(mi, TaskManager.AbstractTasksModel.IsGroupParent)) ? tasksModel.makeModelIndex(row, 0) : mi }
    readonly property bool keepAbove: { rev; return hasWindow && !!tasksModel.data(windowIndex, TaskManager.AbstractTasksModel.IsKeepAbove) }

    function openFor(item, r) {
        row = r
        rev++
        visualParent = item
        visible = true
        requestActivate()
    }
    function close() { visible = false }
    // the menu acts on a row number: when windows come or go, or the order changes, while it is open that row is
    // another app (창 닫기 closed the wrong window). Close it instead of acting on a stale row.
    // 메뉴가 떠 있는 동안 창 목록이 바뀌면 닫아요. 줄 번호(row)가 다른 앱을 가리키게 되기 때문이에요
    property Connections _rowWatch: Connections {     // (a property: the Dialog's default property is mainItem)
        target: tasksModel
        enabled: dlg.visible
        function onRowsInserted() { dlg.close() }
        function onRowsRemoved() { dlg.close() }
        function onRowsMoved() { dlg.close() }
        function onModelReset() { dlg.close() }
        function onLayoutChanged() { dlg.close() }
    }

    property Exec sh: Exec {}

    // process ids of the app's windows (all windows of a group), numbers only
    function pids() {
        rev
        if (!hasWindow) return []
        var out = [], idx = [mi]
        var n = tasksModel.data(mi, TaskManager.AbstractTasksModel.IsGroupParent) ? tasksModel.rowCount(mi) : 0
        if (n > 0) { idx = []; for (var i = 0; i < n; i++) idx.push(tasksModel.makeModelIndex(row, i)) }
        for (var j = 0; j < idx.length; j++) {
            var p = parseInt(tasksModel.data(idx[j], TaskManager.AbstractTasksModel.AppPid))
            if (p > 1 && out.indexOf(p) < 0) out.push(p)
        }
        return out
    }

    function desktopId() {
        var m = url.match(/([^\/:]+)\.desktop$/)
        return m ? m[1] : ""
    }

    mainItem: Item {
        width: 242
        height: col.implicitHeight + 8
        focus: true          // else Esc never reaches it
        Keys.onEscapePressed: dlg.close()

        Rectangle {
            anchors.fill: parent
            radius: Theme.rMd
            color: root.dark ? Qt.rgba(8 / 255, 16 / 255, 26 / 255, Theme.lite ? 0.96 : 0.78) : Qt.rgba(246 / 255, 247 / 255, 250 / 255, Theme.lite ? 0.97 : 0.78)
            border.width: 1
            border.color: root.dark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08)
        }
        Column {
            id: col
            x: 4; y: 4
            width: parent.width - 8

            Item {   // header
                width: parent.width; height: 36
                Kirigami.Icon { x: 10; anchors.verticalCenter: parent.verticalCenter; width: 16; height: 16; source: dlg.appIcon }
                Text {
                    x: 36; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 44; elide: Text.ElideRight
                    text: dlg.appName
                    font.family: Theme.font; font.pixelSize: Theme.fsBody; font.weight: Font.DemiBold
                    color: root.dark ? "#F7F7F8" : "#1B1B1F"
                }
            }
            MenuRow {
                glyph: dlg.pinned ? "pin-off" : "pin"
                text: dlg.pinned ? Tr.t("작업 표시줄에서 고정 해제") : Tr.t("작업 표시줄에 고정")
                visible: dlg.url !== ""
                onTriggered: root.togglePin(dlg.row)
            }
            MenuRow {
                glyph: "trash"
                text: Tr.t("제거")
                // not for the built-in DelayOS apps (part of the system, nothing to remove); DelayStrap is a Store app
                visible: dlg.desktopId() !== "" && !/^(org.delayos.(?!delaystrap)|delay-)/.test(dlg.desktopId())
                onTriggered: sh.run("/usr/local/bin/delay-shell-activate uninstall '" + dlg.desktopId().replace(/'/g, "") + "'")
            }
            MenuRow {
                glyph: ""
                text: Tr.t("항상 위에 표시")
                checked: dlg.keepAbove
                visible: dlg.hasWindow
                onTriggered: tasksModel.requestToggleKeepAbove(dlg.windowIndex)
            }
            MenuRow {
                glyph: "x"
                text: Tr.t("창 닫기")
                visible: dlg.hasWindow
                onTriggered: tasksModel.requestClose(dlg.mi)
            }
            MenuRow {          // like Windows' "End task": ends the app's processes (/usr/local/bin/delay-endtask)
                glyph: "ban"
                text: Tr.t("작업 끝내기")
                visible: dlg.hasWindow && dlg.pids().length > 0
                onTriggered: sh.run("/usr/local/bin/delay-endtask " + dlg.pids().join(" "))
            }
        }
    }

    component MenuRow: Item {
        id: mr
        property string glyph: ""
        property string text: ""
        property bool checked: false
        signal triggered()
        width: parent ? parent.width : 234
        height: visible ? 36 : 0
        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: Theme.rSm
            color: ma.pressed ? (root.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.09))
                 : ma.containsMouse ? (root.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06)) : "transparent"
        }
        Glyph {
            x: 11; anchors.verticalCenter: parent.verticalCenter
            name: mr.glyph; size: 14; stroke: 1.5
            color: root.dark ? "#C9CDD4" : "#3A3E46"
        }
        Text {
            x: 36; anchors.verticalCenter: parent.verticalCenter
            text: mr.text
            font.family: Theme.font; font.pixelSize: Theme.fsBody
            color: root.dark ? "#F7F7F8" : "#1B1B1F"
        }
        Glyph {
            visible: mr.checked
            anchors.right: parent.right; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            name: "check"; size: 14; color: root.accent
        }
        MouseArea {
            id: ma
            anchors.fill: parent
            hoverEnabled: true
            onClicked: { mr.triggered(); dlg.close() }
        }
    }
}
