// 하는 일: 검색 창 위젯이에요. 화면 가운데 위쪽에 자리를 잡고 열고 닫아요 (내용은 CommandBar.qml).
// 부르는 곳: plasmashell 이 패널 위젯으로 불러요 (layout-templates 의 topbar/taskbar 가 넣어요).
//           여는 곳: Win+S(위젯 단축키), 독의 검색 단추, `delay-shell toggle|query commandbar`, krunner-shim.py.
import QtQuick
import QtQuick.Layouts
import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import DelayUI
import DelayShell

// DelayOS Command bar (docs/ko/ui-spec.md §5), Win+S / Win+Q (Win+R opens it in command mode). Headless applet.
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
    function place() {
        const g = ShellBus.screenRect(geo.r), bar = lazy.get()
        bar.posX = Math.round(g.x + (g.width - bar.panelWidth) / 2)
        bar.posY = Math.round(g.y + g.height * 225 / 1080)   // top edge at y=225 on 1080p
        return bar
    }
    function toggle() { place().toggle() }

    Connections { target: Plasmoid; function onActivated() { root.toggle() } }
    ShellListener {
        name: "commandbar"
        onToggleRequested: root.toggle()
        onShowRequested: root.place().open()
        onHideRequested: if (lazy.item) lazy.item.close()
        onQueryRequested: text => { const b = root.place(); b.open(); b.setQuery(text) }
    }

    // built on first use; pre-built a few seconds after login when there is RAM to spare
    // 주의(성능): 이걸 바꾸면 느려져요 — warm: true 를 빼면 로그인 뒤 미리 만들어 두지 않아서 첫 열기가 느려요 (창 첫 표시 35~140 ms)
    LazyPopup { id: lazy; warm: true; sourceComponent: CommandBar {} }
}
