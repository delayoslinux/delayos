// 하는 일: 전체 화면 "모든 앱" 격자예요 (검색 칸, 가나다/알파벳 순 아이콘).
// 부르는 곳: plasmashell 이 패널 위젯으로 불러요 (layout-templates 의 topbar/taskbar 가 넣어요).
//           여는 곳: 시작 메뉴의 "모든 앱" 칩(grid 방식일 때, StartPanel.qml), `delay-shell show allapps`.
import QtQuick
import QtQuick.Layouts
import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.private.kicker as Kicker
import org.kde.kirigami as Kirigami
import DelayUI
import DelayShell

// DelayOS All-apps grid (docs/ko/ui-spec.md §7.2): full-screen, a solid near-black surface (no glass, nothing blurred behind it),
// 281x32 search pill, 7 columns (pitch 149 x 137, 60 px icons), alphabetical, live filter.
// Opened from Start's "모든 앱" chip (delay-shell show allapps) or its own shortcut.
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

    Connections { target: Plasmoid; function onActivated() { root.toggle() } }
    ShellListener {
        name: "allapps"
        onToggleRequested: root.toggle()
        onShowRequested: if (!dash.visible) root.toggle()
        onHideRequested: if (dash.visible) root.toggle()
    }

    function toggle() {
        if (!dash.visible) {
            search.text = ""
            rebuild()
            content.opacity = 0
            fadeIn.restart()
        }
        dash.toggle()
        if (dash.visible)
            search.forceActiveFocus()
    }

    // RootModel row 0 = "all applications", flattened and sorted (same source as Kickoff's All apps)
    Kicker.RootModel {
        id: rootModel
        autoPopulate: false
        appletInterface: root
        flat: true
        sorted: true
        showSeparators: false
        appNameFormat: 0          // name only
        showAllApps: true
        showAllAppsCategorized: false
        showRecentApps: false
        showRecentDocs: false
        showPowerSession: false
        showFavoritesPlaceholder: false
    }
    property var apps: null
    // flat list of {name, icon, row} rebuilt when shown; the filter runs on it (no extra models)
    property var all: []
    function rebuild() {
        // fetched on every show: after an app install the RootModel replaces its child model and a kept one is empty
        if (!apps)
            rootModel.refresh()
        const prev = apps
        apps = rootModel.modelForRow(0)
        if (!apps) return
        // Same model object with the same names in the same rows: keep the array, so the grid keeps its
        // delegates (a new array reset the GridView and built every 60 px icon again on each open). An install
        // or removal gives a new child model or other names, and then the list is built as before.
        // 주의(성능): 이걸 바꾸면 느려져요 — 앱 목록이 그대로면 배열을 그대로 둬요. 새 배열이면 격자가 60 px 아이콘을 열 때마다 전부 다시 만들어요
        if (apps === prev && apps.count === _names.length) {
            let same = true
            for (let i = 0; i < apps.count && same; i++)
                same = String(apps.data(apps.index(i, 0), Qt.DisplayRole) || "") === _names[i]
            if (same) return
        }
        let list = [], names = []
        for (let i = 0; i < apps.count; i++) {
            const idx = apps.index(i, 0)
            const name = String(apps.data(idx, Qt.DisplayRole) || "")
            names.push(name)
            list.push({ name: name, icon: apps.data(idx, Qt.DecorationRole), row: i })
        }
        list.sort((a, b) => a.name.localeCompare(b.name, "ko"))
        _names = names
        all = list
    }
    property var _names: []          // display names by source row at the last rebuild
    // 20 s after the grid closed its icon tiles go (12-12: ~15 MB PSS kept for the session); the next open
    // builds the list again like the first one. The freed heap goes back through ShellBus.trimSoon().
    Connections {
        target: dash
        function onVisibleChanged() { if (dash.visible) freeLater.stop(); else freeLater.restart() }
    }
    Timer {
        id: freeLater
        interval: 20000
        onTriggered: {
            if (dash.visible) return
            root.all = []
            root._names = []
            ShellBus.trimSoon()
        }
    }
    readonly property var shown: {
        const q = search.displayText.trim().toLowerCase()      // with the composing Hangul syllable
        return q ? all.filter(a => a.name.toLowerCase().indexOf(q) >= 0) : all
    }
    function launch(row) {
        apps.trigger(row, "", null)
        dash.toggle()
    }

    Kicker.DashboardWindow {
        id: dash
        backgroundColor: Qt.rgba(15 / 255, 19 / 255, 24 / 255, 0.97)
        keyEventProxy: search
        // DashboardWindow takes Esc itself (keyEscapePressed) and never passes it to the items, so the Keys
        // handlers below did not run: Esc left the grid open (Korean ISO, 2026.12.05). Like Start's search:
        // the first Esc clears the text, the next one closes the grid.
        onKeyEscapePressed: {
            if (search.text !== "") search.text = ""
            else dash.toggle()
        }

        mainItem: Item {
            id: content
            anchors.fill: parent
            NumberAnimation on opacity { id: fadeIn; running: false; from: 0; to: 1; duration: Theme.ms(150); easing.type: Easing.OutCubic }

            // soft vignette
            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    GradientStop { position: 0.0; color: Qt.rgba(0, 0, 0, 0.25) }
                    GradientStop { position: 0.5; color: "transparent" }
                    GradientStop { position: 1.0; color: Qt.rgba(0, 0, 0, 0.35) }
                }
            }
            MouseArea {
                anchors.fill: parent
                onClicked: dash.toggle()
            }

            Rectangle {
                id: pill
                anchors.horizontalCenter: parent.horizontalCenter
                y: Math.round(parent.height * 73 / 1080)
                width: 281
                height: 32
                radius: 16
                color: Qt.rgba(1, 1, 1, 0.08)
                border.width: 1
                border.color: Qt.rgba(1, 1, 1, 0.06)
                Row {
                    anchors.centerIn: parent
                    spacing: 6
                    visible: search.displayText === ""
                    Glyph { name: "search"; size: 13; color: Theme.text3; anchors.verticalCenter: parent.verticalCenter }
                    Text { text: Tr.t("검색"); font.family: Theme.font; font.pixelSize: 12; color: Theme.text3 }
                }
                TextInput {
                    id: search
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    verticalAlignment: TextInput.AlignVCenter
                    horizontalAlignment: TextInput.AlignHCenter
                    font.family: Theme.font
                    font.pixelSize: 13
                    color: "#FFFFFF"
                    clip: true
                    focus: true
                    cursorVisible: text.length > 0
                    // keyboard: ↓ selects the first app, then ← → ↑ ↓ move the selection over the grid (↑ on the first
                    // row gives the arrows back to the text), Enter starts the selected app (the first when none is
                    // selected), typing filters and drops the selection. Before, only the first match could be started.
                    onAccepted: if (root.shown.length > 0) root.launch(root.shown[grid.keyNav ? Math.min(grid.currentIndex, root.shown.length - 1) : 0].row)
                    onDisplayTextChanged: grid.keyNav = false
                    Keys.onPressed: (e) => {
                        const n = root.shown.length, c = grid.cols, i = grid.currentIndex
                        if (n === 0) return
                        if (e.key === Qt.Key_Down) { grid.currentIndex = grid.keyNav ? Math.min(n - 1, i + c) : 0; grid.keyNav = true }
                        else if (e.key === Qt.Key_Up && grid.keyNav) { if (i < c) grid.keyNav = false; else grid.currentIndex = i - c }
                        else if (e.key === Qt.Key_Right && grid.keyNav) grid.currentIndex = Math.min(n - 1, i + 1)
                        else if (e.key === Qt.Key_Left && grid.keyNav) grid.currentIndex = Math.max(0, i - 1)
                        else return
                        grid.positionViewAtIndex(grid.currentIndex, GridView.Contain)
                        e.accepted = true
                    }
                }
            }

            Text {      // empty state: the filter matched nothing
                visible: root.shown.length === 0 && search.displayText.trim() !== ""
                anchors.horizontalCenter: parent.horizontalCenter
                y: Math.round(parent.height * 160 / 1080) + 40
                text: Tr.t("검색 결과가 없습니다")
                font.family: Theme.font
                font.pixelSize: 14
                color: Qt.rgba(1, 1, 1, 0.7)
            }
            GridView {
                id: grid
                // 7 columns as in the spec; fewer when the screen is narrower (1080p at 200 % is 960 px)
                readonly property int cols: Math.max(3, Math.min(7, Math.floor((parent.width - 40) / 149)))
                width: cols * 149
                anchors.horizontalCenter: parent.horizontalCenter
                y: Math.round(parent.height * 160 / 1080) - 10
                height: parent.height - y - 40
                cellWidth: 149
                cellHeight: 137
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: root.shown
                property bool keyNav: false
                onModelChanged: keyNav = false
                // the key selection: drawn in the frame of the key, slides to the next cell (translation)
                highlightFollowsCurrentItem: false
                highlight: Rectangle {
                    visible: grid.keyNav && grid.currentItem !== null
                    x: grid.currentItem ? grid.currentItem.x + (grid.cellWidth - 112) / 2 : 0
                    y: grid.currentItem ? grid.currentItem.y : 0
                    width: 112; height: 112; radius: Theme.rMd
                    color: Qt.rgba(1, 1, 1, 0.10); border.width: 2; border.color: Theme.accent
                    Behavior on x { enabled: Theme.motion > 0; NumberAnimation { duration: Theme.slideMs; easing.type: Easing.OutCubic } }
                    Behavior on y { enabled: Theme.motion > 0; NumberAnimation { duration: Theme.slideMs; easing.type: Easing.OutCubic } }
                }
                delegate: Item {
                    required property var modelData
                    width: 149
                    height: 137
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 0
                        width: 112
                        height: 112
                        radius: Theme.rMd
                        color: Qt.rgba(1, 1, 1, 0.07)
                        visible: cellMouse.containsMouse
                    }
                    Kirigami.Icon {
                        id: ic
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 10
                        width: 60
                        height: 60
                        source: parent.modelData.icon
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.top: ic.bottom
                        anchors.topMargin: 10
                        width: 136
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        text: parent.modelData.name
                        font.family: Theme.font
                        font.pixelSize: 12
                        color: "#FFFFFF"
                    }
                    MouseArea {
                        id: cellMouse
                        anchors.fill: parent
                        anchors.margins: 18
                        hoverEnabled: true
                        onClicked: root.launch(parent.modelData.row)
                    }
                }
            }
        }
    }
}
