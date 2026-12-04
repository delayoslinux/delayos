import QtQuick
import DelayShell as DS
import DelayUI

// Right-click area for the parts of a DelayOS bar that have no menu of their own (top bar, status
// area, gaming pill): a small DelayOS menu instead of Plasma's "configure panel" menu.
//   BarContextArea { anchors.fill: parent; taskbar: root.taskbar }
// Put it first in the representation, so buttons above it keep their left clicks.
MouseArea {
    id: area
    property bool taskbar: false        // true on the bottom taskbar: the menu opens upwards
    acceptedButtons: Qt.RightButton

    Exec { id: sh }
    function entries() {
        return [
            { text: Tr.t("작업 관리자"), glyph: "activity", run: function() { DS.AppLaunch.launch("taskmanager") } },
            { text: Tr.t("바탕 화면 보기"), glyph: "monitor",
              run: function() { sh.run("qdbus6 org.kde.kglobalaccel /component/kwin org.kde.kglobalaccel.Component.invokeShortcut 'Show Desktop'") } },
            { separator: true },
            { text: area.taskbar ? Tr.t("독으로 전환") : Tr.t("작업 표시줄로 전환"), glyph: "arrow-left-right",
              run: function() { sh.run("setsid -f /usr/local/bin/delay-shell-layout " + (area.taskbar ? "dock" : "taskbar")) } },
            { text: Tr.t("설정"), glyph: "settings", run: function() { DS.AppLaunch.launch("settings") } }
        ]
    }
    onClicked: (m) => {
        if (!loader.item) loader.active = true
        var menu = loader.item
        if (!menu) return
        if (menu.visible) { menu.close(); return }
        // the rows depend on `taskbar` only: built again only when that changed (a new list rebuilds every row)
        if (!menu.entries.length || menu._forTaskbar !== area.taskbar) { menu.entries = entries(); menu._forTaskbar = area.taskbar }
        var top = area.mapToItem(null, 0, 0).y      // distance from the bar window's top edge
        if (area.taskbar) menu.popupAt(area, m.x, -8 - top, true)
        else menu.popupAt(area, m.x, area.Window.height - top + 6, false)
    }
    Loader { id: loader; active: false; sourceComponent: BarMenu { panelWidth: 216; property var _forTaskbar: null } }
}
