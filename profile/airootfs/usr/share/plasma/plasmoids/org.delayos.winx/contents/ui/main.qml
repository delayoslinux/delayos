// 하는 일: Win+X 빠른 메뉴예요 (설정 바로 가기, 터미널, 작업 관리자, 종료 메뉴 …).
// 부르는 곳: plasmashell 이 패널 위젯으로 불러요 (layout-templates 의 topbar/taskbar 가 넣어요).
//           여는 곳: Win+X(위젯 단축키), 시작 단추/로고 우클릭(Activator.toggle("winx")).
import QtQuick
import QtQuick.Layouts
import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import DelayUI
import DelayShell

// DelayOS Win+X quick menu (docs/ko/ui-spec.md §7.3): 252x513 glass menu centred above the dock.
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
        const g = ShellBus.screenRect(geo.r), menu = lazy.get()
        menu.posX = Math.round(g.x + (g.width - menu.panelWidth) / 2)
        menu.posY = Math.max(g.y + Metrics.topBarHeight + 6, Math.round(g.y + g.height - Metrics.dockTop - 17 - menu.panelHeight))
        return menu
    }
    function toggle() { place().toggle() }

    Connections { target: Plasmoid; function onActivated() { root.toggle() } }
    ShellListener {
        name: "winx"
        onToggleRequested: root.toggle()
        onShowRequested: root.place().open()
        onHideRequested: if (lazy.item) lazy.item.close()
    }

    Runner { id: runner }

    LazyPopup {
        id: lazy                     // built on first use
        sourceComponent: PopupWindow {
            id: menu
            panelWidth: 252
            // 13 rows x 36 + 3 separators x 9 + 12 = 507 (~513 in [W 4:14])
            panelHeight: 13 * 36 + 3 * 9 + 12
            radius: Theme.rMd

            onAboutToShow: { MenuNav.reset(col); keyHl.sync() }
            function run(cmd) { runner.exec(cmd); menu.close() }
            // DelayOS apps start in-process through KIO (AppLaunch), not through the delay-shell helper
            function launch(key) { AppLaunch.launch(key); menu.close() }

            FocusScope {
                anchors.fill: parent
                focus: true
                Keys.onEscapePressed: menu.close()
                Keys.onDownPressed: { MenuNav.move(col, 1); keyHl.sync() }
                Keys.onUpPressed: { MenuNav.move(col, -1); keyHl.sync() }
                Keys.onReturnPressed: MenuNav.trigger(col)
                Keys.onEnterPressed: MenuNav.trigger(col)
                Keys.onSpacePressed: MenuNav.trigger(col)
                MenuKeyHighlight { id: keyHl; col: col }
                Column {
                    id: col
                    y: 6
                    width: parent.width
                    MenuItem { rowHeight: 36; text: Tr.t("설치된 앱"); glyph: "list"; onTriggered: menu.run("delay-settings installed") }
                    MenuItem { rowHeight: 36; text: Tr.t("전원 옵션"); glyph: "power"; onTriggered: menu.run("delay-settings power") }
                    MenuItem { rowHeight: 36; text: Tr.t("시스템"); glyph: "monitor"; onTriggered: menu.launch("settings") }
                    MenuItem { rowHeight: 36; text: Tr.t("드라이버"); glyph: "cpu"; onTriggered: menu.run("delay-shell launch drivers || delay-shell launch settings") }
                    MenuItem { rowHeight: 36; text: Tr.t("네트워크 연결"); glyph: "wifi"; onTriggered: { runner.launch("kcmshell6 kcm_networkmanagement"); menu.close() } }
                    MenuItem { rowHeight: 36; text: Tr.t("디스크 관리"); glyph: "hard-drive"; onTriggered: menu.run("delay-shell launch disks") }
                    MenuItem { rowHeight: 36; text: Tr.t("터미널"); glyph: "terminal"; onTriggered: menu.launch("terminal") }
                    MenuItem { rowHeight: 36; text: Tr.t("터미널(관리자)"); glyph: "terminal"; onTriggered: menu.run("delay-terminal --admin") }
                    MenuItem { separator: true }
                    MenuItem { rowHeight: 36; text: Tr.t("작업 관리자"); glyph: "activity"; onTriggered: menu.launch("taskmanager") }
                    MenuItem { rowHeight: 36; text: Tr.t("설정"); glyph: "settings"; onTriggered: menu.launch("settings") }
                    MenuItem { rowHeight: 36; text: Tr.t("파일 탐색기"); glyph: "folder"; onTriggered: menu.launch("files") }
                    MenuItem { rowHeight: 36; text: Tr.t("검색"); glyph: "search"; onTriggered: { menu.close(); ShellBus.show("commandbar") } }
                    MenuItem { separator: true }
                    MenuItem {
                        id: powerItem
                        rowHeight: 36
                        text: Tr.t("종료 또는 로그아웃")
                        glyph: "power"
                        submenu: true
                        forceHighlight: powerMenu.visible
                        onTriggered: {
                            const p = powerItem.mapToItem(null, powerItem.width, 0)
                            powerMenu.posX = Math.round(menu.x + p.x + 4)
                            powerMenu.posY = Math.round(menu.y + p.y - 6)
                            powerMenu.open()
                        }
                    }
                    MenuItem { separator: true }
                    MenuItem {
                        rowHeight: 36
                        text: Tr.t("바탕 화면")
                        glyph: "monitor"
                        onTriggered: menu.run("qdbus6 org.kde.kglobalaccel /component/kwin org.kde.kglobalaccel.Component.invokeShortcut 'Show Desktop'")
                    }
                }
            }

            PowerMenu {
                id: powerMenu
                onActionTaken: menu.close()
                onAboutToShow: menu.autoClose = false
                onClosed: { menu.autoClose = true; giveBack(menu) }
            }
        }
    }
}
