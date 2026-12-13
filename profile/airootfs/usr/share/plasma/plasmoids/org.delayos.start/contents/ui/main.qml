// 하는 일: 시작 메뉴 위젯이에요. 화면에서 자리를 잡고 열고 닫아요 (내용은 StartPanel.qml). "모든 앱" 방식(list/grid)도 읽어요.
// 부르는 곳: plasmashell 이 패널 위젯으로 불러요 (layout-templates 의 topbar/taskbar 가 넣어요).
//           여는 곳: Win 키(launchermenu), 독/상단 바의 시작 단추, `delay-shell toggle start`.
import QtQuick
import QtQuick.Layouts
import QtCore
import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import DelayUI
import DelayShell

// DelayOS Start menu (docs/ko/ui-spec.md §4). Headless applet: it has no visible panel item, the
// dock's Start button opens it through `delay-shell toggle start` / the Meta key
// (X-Plasma-Provides org.kde.plasma.launchermenu -> PlasmaShell.activateLauncherMenu).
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
        Layout.minimumWidth: 0
        Layout.preferredWidth: 0
        Layout.maximumWidth: 0
        Layout.minimumHeight: 0
        Layout.preferredHeight: 0
    }

    // screen geometry of the screen this applet lives on
    Item { id: geo; readonly property rect r: Qt.rect(Screen.virtualX, Screen.virtualY, Screen.width, Screen.height) }

    function place() {
        const g = ShellBus.screenRect(geo.r), panel = lazy.get()
        // 꼭 있어야 해요: Start는 늘 화면 위쪽과 독 사이에 들어가요 (독을 덮지 않아요). 1366x768 125 % 부터,
        // 1080p 150 % 부터 628 px가 들어가지 않아서 위에 붙고 독을 덮었어요 (12-13).
        // bottom edge 22 px above the dock top; 628 px as in the spec, shorter on a short screen: 추천 shrinks first,
        // then pinned rows are left out (StartPanel grid.shown). Below the top bar + 6 while 검색 + one pinned row +
        // the footer (278 px) fit there; on the shortest screens (1366x768 at 200 %: 384 px) it may cover the top bar
        // (6 px from the screen top) rather than the dock.
        const bottom = g.y + g.height - Metrics.dockTop - 22
        let h = Math.min(628, bottom - (g.y + Metrics.topBarHeight + 6))
        if (h < 278) h = Math.min(278, bottom - (g.y + 6))
        panel.panelHeight = Math.round(h)
        panel.posX = Math.round(g.x + (g.width - panel.panelWidth) / 2)
        panel.posY = Math.round(bottom - panel.panelHeight)
        return panel
    }
    function toggle() { place().toggle() }

    // 모든 앱: "list" (the Windows 11 style list inside Start, AllAppsList.qml) or "grid" (Start closes and the
    // full-screen org.delayos.allapps grid opens, the design before round 17). 설정 › 개인 설정 › 시작 writes
    // ~/.config/delayos/StartAllApps.qml and tells a running shell with `delay-shell query start-allapps <style>`;
    // without a choice of the user the system default /etc/delayos/StartAllApps.qml decides (the Korean ISO
    // writes "grid" there, build.sh --flavor ko), else "list".
    function readStyle(url) {
        const c = Qt.createComponent(url)
        if (c.status !== Component.Ready) return ""
        const o = c.createObject(root)
        const v = o && o.style ? String(o.style) : ""
        if (o) o.destroy()
        return (v === "list" || v === "grid") ? v : ""
    }
    property string allAppsStyle: readStyle(StandardPaths.writableLocation(StandardPaths.ConfigLocation) + "/delayos/StartAllApps.qml")
                                  || readStyle("file:///etc/delayos/StartAllApps.qml") || "list"
    ShellListener {
        name: "start-allapps"
        onQueryRequested: text => { if (text === "list" || text === "grid") root.allAppsStyle = text }
    }

    Connections {
        target: Plasmoid
        function onActivated() { root.toggle() }
    }
    ShellListener {
        name: "start"
        onToggleRequested: root.toggle()
        onShowRequested: root.place().open()
        onHideRequested: if (lazy.item) lazy.item.close()
        onQueryRequested: text => { const p = root.place(); p.open(); p.setQuery(text) }
    }

    // built on first use; pre-built a few seconds after login when there is RAM to spare
    // 주의(성능): 이걸 바꾸면 느려져요 — warm: true 를 빼면 로그인 뒤 미리 만들어 두지 않아서 첫 열기가 느려요 (창 첫 표시 35~140 ms)
    LazyPopup { id: lazy; warm: true; sourceComponent: StartPanel { applet: root } }
}
