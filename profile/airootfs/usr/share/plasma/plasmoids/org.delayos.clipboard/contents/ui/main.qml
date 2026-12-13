// 하는 일: 클립보드/이모지 패널 위젯이에요. 화면 오른쪽 아래에 자리를 잡고 탭을 골라 열어요.
// 부르는 곳: plasmashell 이 패널 위젯으로 불러요 (layout-templates 의 topbar/taskbar 가 넣어요).
//           여는 곳: Win+V(위젯 단축키), Win+.(`delay-shell toggle emoji`).
import QtQuick
import QtQuick.Layouts
import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import DelayUI
import DelayShell

// DelayOS clipboard history + emoji panel (docs/ko/ui-spec.md §6.5).
// Win+V: this applet's global shortcut (or `delay-shell toggle clipboard`);
// Win+. : `delay-shell toggle emoji` (kglobalaccel desktop file org.delayos.emoji-panel.desktop).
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

    readonly property bool bottomBar: Plasmoid.location === PlasmaCore.Types.BottomEdge
    // 10 px above the bar the status applet measured (the floating pill stands higher than the taskbar)
    readonly property int bottomGap: ShellBus.barTop > 0 ? ShellBus.barTop + 10 : Metrics.taskbarTop
    Item { id: geo; readonly property rect r: Qt.rect(Screen.virtualX, Screen.virtualY, Screen.width, Screen.height) }
    // place(true): its height changed while open: stay on the screen it opened on (a click on another screen's pill)
    property rect _openRect: Qt.rect(0, 0, 0, 0)
    function place(again) {
        const g = again && _openRect.width > 0 ? _openRect : (_openRect = ShellBus.screenRect(geo.r)), panel = lazy.get()
        // first open: the panel gets its real height only after this; place it again once that is in
        if (!again) Qt.callLater(function () { root.place(true) })
        panel.posX = Math.round(g.x + g.width - Metrics.edgeMargin - panel.panelWidth)
        // 12-10: above the bottom bar of the taskbar layout (it covered the tray and the clock), like the calendar
        panel.posY = Math.round(g.y + g.height - (bottomBar ? root.bottomGap : Metrics.edgeMargin) - panel.panelHeight)
        return panel
    }
    function toggleTab(tab) {
        const panel = lazy.get()
        if (panel.shown && panel.tab === tab) {
            panel.close()
            return
        }
        showTab(tab)
    }
    function showTab(tab) { const panel = lazy.get(); panel.tab = tab; place(); panel.open() }

    Connections { target: Plasmoid; function onActivated() { root.toggleTab("clipboard") } }
    ShellListener {
        name: "clipboard"
        onToggleRequested: root.toggleTab("clipboard")
        onShowRequested: root.showTab("clipboard")
        onHideRequested: if (lazy.item) lazy.item.close()
    }
    ShellListener {
        name: "emoji"
        onToggleRequested: root.toggleTab("emoji")
        onShowRequested: root.showTab("emoji")
        onHideRequested: if (lazy.item) lazy.item.close()
    }

    LazyPopup { id: lazy; sourceComponent: ClipEmojiPanel {} }   // built on first use
}
