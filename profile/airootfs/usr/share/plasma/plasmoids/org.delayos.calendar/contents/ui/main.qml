// 하는 일: 달력 팝업 위젯이에요. 화면에서 자리를 잡고 열고 닫아요 (내용은 CalendarPopover.qml).
// 부르는 곳: plasmashell 이 패널 위젯으로 불러요 (layout-templates 의 topbar/taskbar 가 넣어요).
//           여는 곳: 시계 단추(status/main.qml), `delay-shell toggle calendar`.
import QtQuick
import QtQuick.Layouts
import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import DelayUI
import DelayShell

// DelayOS calendar popover (docs/ko/ui-spec.md §6.4): opened by the top-bar clock (delay-shell toggle calendar).
PlasmoidItem {
    id: root
    Plasmoid.backgroundHints: PlasmaCore.Types.NoBackground
    preferredRepresentation: compactRepresentation
    // 1 px slot in the panel (0 makes Plasma fall back to the panel thickness, 45 px): the popup host must
    // not widen the "fit" system group of the split layout
    Layout.minimumWidth: 1; Layout.preferredWidth: 1; Layout.maximumWidth: 1
    // headless: hidden in the panel so it takes no slot or spacing (the split pill had ~41 px of empty space)
    Plasmoid.status: PlasmaCore.Types.HiddenStatus
    activationTogglesExpanded: false
    compactRepresentation: Item {
        Layout.minimumWidth: 0; Layout.preferredWidth: 0; Layout.maximumWidth: 0
        Layout.minimumHeight: 0; Layout.preferredHeight: 0
    }

    Item { id: geo; readonly property rect r: Qt.rect(Screen.virtualX, Screen.virtualY, Screen.width, Screen.height) }
    // place(true): its height changed while open: stay on the screen it opened on (a click on another screen's pill)
    property rect _openRect: Qt.rect(0, 0, 0, 0)
    function place(again) {
        const g = again && _openRect.width > 0 ? _openRect : (_openRect = ShellBus.screenRect(geo.r)), cal = lazy.get()
        // first open: the panel gets its real height only after this; place it again once that is in
        if (!again) Qt.callLater(function () { root.place(true) })
        cal.posX = Math.round(g.x + g.width - Metrics.edgeMargin - cal.panelWidth)
        // taskbar layout (panel at the bottom): sit above the taskbar instead of under the top bar
        cal.posY = bottomBar ? Math.round(g.y + g.height - root.bottomGap - cal.panelHeight)
                             : Math.round(g.y + Metrics.popupTop)
        return cal
    }
    readonly property bool bottomBar: Plasmoid.location === PlasmaCore.Types.BottomEdge
    // 10 px above the bar the status applet measured (the floating pill stands higher than the taskbar)
    readonly property int bottomGap: ShellBus.barTop > 0 ? ShellBus.barTop + 10 : Metrics.taskbarTop
    Connections {
        target: lazy.item
        enabled: root.bottomBar
        function onPanelHeightChanged() { root.place(true) }
    }
    function toggle() { place().toggle() }

    Connections { target: Plasmoid; function onActivated() { root.toggle() } }
    ShellListener {
        name: "calendar"
        onToggleRequested: root.toggle()
        onShowRequested: root.place().open()
        onHideRequested: if (lazy.item) lazy.item.close()
    }

    // built on first use; with 8 GB or more it is built and shown once invisibly after login
    LazyPopup { id: lazy; warmBig: true; sourceComponent: CalendarPopover {} }
}
