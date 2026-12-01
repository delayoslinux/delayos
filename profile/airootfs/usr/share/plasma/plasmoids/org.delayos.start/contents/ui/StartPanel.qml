import QtQuick
import org.kde.kirigami as Kirigami
import org.kde.plasma.private.kicker as Kicker
import org.kde.milou as Milou
import org.kde.coreaddons as KCoreAddons
import DelayUI
import DelayShell

// §4.1-4.3: 640x628 glass panel, search, 고정됨 grid, 추천, user row, search results.
PopupWindow {
    id: panel
    panelWidth: 640
    panelHeight: 628
    radius: Theme.rPopup

    // displayText: with the Hangul input method the syllable being composed (preedit) is not in text yet
    readonly property bool searching: search.input.displayText.trim().length > 0
    readonly property int side: 23     // (640 - 594) / 2

    onAboutToShow: {
        search.clear()
        results.currentIndex = 0
        grid.cur = 0
    }
    // 추천 is read again when Start has closed, not when it opens: the refresh is a query of the activity
    // database and a rebuild of the grid on this (the GUI) thread, and it sat in front of every open's first
    // frame. The model also follows files opened meanwhile by itself.
    onClosed: recent.refresh()
    onShownChanged: if (shown) search.focusInput()

    // 고정됨/추천 <-> results: the pane that comes is drawn in the frame of the key and settles from 50 %
    // opacity and 6 px lower (opacity + translation); the pane that goes is hidden at once
    onSearchingChanged: {
        paneIn.stop()
        home.opacity = 1; resultsPane.opacity = 1; homeShift.y = 0; resShift.y = 0
        if (!shown || Theme.motion <= 0) return
        paneIn.pane = searching ? resultsPane : home
        paneIn.tr = searching ? resShift : homeShift
        paneIn.start()
    }
    ParallelAnimation {
        id: paneIn
        property Item pane: null
        property var tr: null
        NumberAnimation { target: paneIn.pane; property: "opacity"; from: paneIn.pane === resultsPane ? 0.85 : 0.5; to: 1; duration: Theme.swapMs; easing.type: Easing.OutCubic }
        NumberAnimation { target: paneIn.tr; property: "y"; from: 6; to: 0; duration: Theme.swapMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeOut }
    }

    Runner { id: runner }
    KCoreAddons.KUser { id: kuser }

    function setQuery(t) { search.text = t; search.input.cursorPosition = t.length }
    function launchCmd(cmd) { runner.exec(cmd); panel.close() }
    function launchPinned(i) { pinned.trigger(i, "", null); panel.close() }
    // a printable key on a tile, 모든 앱 or the power button: back to the search field with that key typed
    function typeAhead(e) {
        if (!e.text || e.text.trim() === "" || (e.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)))
            return
        search.focusInput()
        setQuery(search.text + e.text)
        e.accepted = true
    }

    // ---------------------------------------------------------------- pinned apps
    readonly property var pinnedKeys: ["files", "store", "notepad", "calculator", "settings", "taskmanager",
                                       "android", "terminal", "snip", "drivers", "welcome"]
    property var pinnedLabels: []
    Kicker.SimpleFavoritesModel {
        id: probe
        // every candidate desktop id; the model keeps only those that exist
        favorites: {
            let all = []
            for (const k of panel.pinnedKeys) all = all.concat(Metrics.apps[k])
            return all
        }
        onFavoritesChanged: panel.resolvePinned()
        Component.onCompleted: panel.resolvePinned()
    }
    function resolvePinned() {
        const valid = probe.favorites.map(f => String(f).replace(/^applications:/, ""))
        let ids = [], labels = []
        for (const k of pinnedKeys) {
            const cands = Metrics.apps[k]
            for (let i = 0; i < cands.length; i++) {
                if (valid.indexOf(cands[i]) >= 0) {
                    ids.push(cands[i])
                    // DelayOS apps carry their own Korean Name; KDE fallbacks get the DelayOS label
                    labels.push(i > 0 ? Metrics.appLabels[k] : "")
                    break
                }
            }
        }
        pinnedLabels = labels
        if (String(pinned.favorites) !== String(ids))
            pinned.favorites = ids
    }
    Kicker.SimpleFavoritesModel { id: pinned }

    Kicker.RecentUsageModel {
        id: recent
        shownItems: Kicker.RecentUsageModel.OnlyDocs
        ordering: Kicker.RecentUsageModel.Recent
    }

    // ---------------------------------------------------------------- search model
    SearchModel {
        id: sm
        query: panel.searching ? search.input.displayText : ""
        // + the web row = 7 rows of 60 px: what fits between the heading and the user row (fewer on short screens)
        maxRows: Math.max(2, Math.min(6, Math.floor((panel.panelHeight - 122 - 56) / 60) - 1))
                             // (with 7 + 1 the last row lay over the user row)
        onRowsChanged: results.currentIndex = 0
        onDone: panel.close()
    }
    // ---------------------------------------------------------------- UI
    FocusScope {
        id: scope
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: panel.close()

        SearchField {
            id: search
            x: panel.side
            y: 16
            width: 594
            height: 43
            placeholder: "앱, 파일, 웹 검색"
            focus: true
            onTextChanged: results.currentIndex = 0
            onAccepted: if (panel.searching) sm.activate(results.currentIndex)
            // searching: ↓ ↑ Tab move the result selection. On the home pane ↓ goes into 고정됨 and Tab to 모든 앱
            // (then 고정됨, the power button and back here), so Start can be used without the mouse
            input.Keys.onDownPressed: panel.searching ? results.move(1) : grid.enter(0)
            input.Keys.onUpPressed: if (panel.searching) results.move(-1)
            input.Keys.onTabPressed: panel.searching ? results.move(1) : chipMouse.forceActiveFocus(Qt.TabFocusReason)
            input.Keys.onBacktabPressed: if (!panel.searching) powerMouse.forceActiveFocus(Qt.BacktabFocusReason)
        }

        // ----------------------------------------------- home: 고정됨 + 추천
        Item {
            id: home
            anchors.fill: parent
            visible: !panel.searching
            transform: Translate { id: homeShift }

            Text {
                x: panel.side + 5
                y: 100 - height / 2
                text: "고정됨"
                font.family: Theme.font
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: Theme.text1
            }
            Rectangle {
                id: allChip
                x: panel.side + 594 - width
                y: 87
                width: chipRow.implicitWidth + 22
                height: 26
                radius: 13
                color: chipMouse.containsMouse ? Qt.rgba(1, 1, 1, Theme.dark ? 0.18 : 0.9) : Qt.rgba(1, 1, 1, Theme.dark ? 0.12 : 0.6)
                Row {
                    id: chipRow
                    anchors.centerIn: parent
                    spacing: 4
                    Text {
                        text: "모든 앱"
                        font.family: Theme.font
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        color: Theme.text1
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Glyph { name: "chevron-right"; size: 12; anchors.verticalCenter: parent.verticalCenter }
                }
                MouseArea {
                    id: chipMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onActiveFocusChanged: Theme.focusRing(allChip, activeFocus)
                    KeyNavigation.tab: grid
                    KeyNavigation.backtab: search.input
                    KeyNavigation.down: grid
                    KeyNavigation.up: search.input
                    Keys.onPressed: (e) => { if (Theme.isActivate(e)) { if (!e.isAutoRepeat) clicked(null); e.accepted = true } else panel.typeAhead(e) }
                    onClicked: { panel.close(); ShellBus.show("allapps") }
                }
            }

            // 6 columns, pitch 99 x 97, icon 40, label 12 px 8 px below.
            // Keyboard (from the search field with ↓, or Tab): ← → ↑ ↓ / Home / End move the accent ring from
            // tile to tile, Enter / Space start the app, ↑ on the first row goes back to the search field, ↓ on
            // the last row to the power button, typing goes back to the search field with the key.
            // The ring is the program's one Theme.focusRing, shown in the frame of the key (it settles from 5 %).
            Grid {
                id: grid
                x: panel.side
                y: 124
                columns: 6
                property int cur: 0
                activeFocusOnTab: true
                KeyNavigation.tab: powerMouse
                KeyNavigation.backtab: chipMouse
                function tile(i) { const t = tiles.itemAt(i); return t ? t.box : null }
                function enter(i) {
                    if (tiles.count === 0) return
                    cur = Math.max(0, Math.min(tiles.count - 1, i))
                    forceActiveFocus(Qt.TabFocusReason)
                }
                function go(i) {
                    if (i < 0 || i >= tiles.count || i === cur) return
                    Theme.focusRing(tile(cur), false)
                    cur = i
                    Theme.focusRing(tile(cur), true)
                }
                onActiveFocusChanged: {
                    if (cur >= tiles.count) cur = 0
                    Theme.focusRing(tile(cur), activeFocus)
                }
                Keys.onPressed: (e) => {
                    const n = tiles.count, c = columns, row = Math.floor(cur / c), last = Math.floor((n - 1) / c)
                    if (Theme.isActivate(e)) { if (!e.isAutoRepeat) panel.launchPinned(cur) }
                    else if (e.key === Qt.Key_Right) go(Math.min(n - 1, cur + 1))
                    else if (e.key === Qt.Key_Left) go(Math.max(0, cur - 1))
                    else if (e.key === Qt.Key_Home) go(0)
                    else if (e.key === Qt.Key_End) go(n - 1)
                    else if (e.key === Qt.Key_Up) { if (row > 0) go(cur - c); else search.focusInput() }
                    else if (e.key === Qt.Key_Down) { if (row < last) go(Math.min(n - 1, cur + c)); else powerMouse.forceActiveFocus(Qt.TabFocusReason) }
                    else { panel.typeAhead(e); return }
                    e.accepted = true
                }
                Repeater {
                    id: tiles
                    model: pinned
                    delegate: Item {
                        width: 99
                        height: 97
                        property alias box: hl
                        Rectangle {
                            id: hl
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 12
                            width: 72
                            height: 72
                            radius: Theme.rMd
                            // transparent when idle (no node is drawn), so the focus ring has a parent of the
                            // tile's size and shape
                            color: tileMouse.pressed ? Qt.rgba(1, 1, 1, 0.12) : tileMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.08) : "transparent"
                        }
                        Kirigami.Icon {
                            id: appIcon
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 24
                            width: 40
                            height: 40
                            source: model.decoration
                            // hover lifts, a press dips (scale only)
                            scale: tileMouse.pressed ? 0.9 : tileMouse.containsMouse ? 1.06 : 1
                            Behavior on scale { NumberAnimation { duration: Theme.fastMs; easing.type: Easing.OutCubic } }
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.top: appIcon.bottom
                            anchors.topMargin: 8
                            width: 92
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideRight
                            text: panel.pinnedLabels[index] || model.display || ""
                            font.family: Theme.font
                            font.pixelSize: 12
                            color: Theme.text1
                        }
                        MouseArea {
                            id: tileMouse
                            anchors.fill: parent
                            anchors.margins: 12
                            hoverEnabled: true
                            onClicked: panel.launchPinned(index)
                        }
                    }
                }
            }

            Text {
                x: panel.side + 5
                y: 367 - height / 2
                text: "추천"
                font.family: Theme.font
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: Theme.text1
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 414 - height / 2
                visible: recentGrid.count === 0
                text: "파일을 열면 여기에 표시됩니다."
                font.family: Theme.font
                font.pixelSize: 12
                color: Theme.text2
            }
            GridView {
                id: recentGrid
                x: panel.side
                y: 386
                width: 594
                height: Math.max(0, Math.min(168, panel.panelHeight - 56 - 386))   // short screens: fewer rows
                visible: height >= 56
                cellWidth: 297
                cellHeight: 56
                interactive: false
                clip: true
                model: recent
                // a file opened meanwhile moves to the front: the others slide to their new cells, the new one
                // settles in (translation / opacity; nothing runs when the model is simply reloaded)
                add: Transition { enabled: Theme.motion > 0
                    NumberAnimation { property: "opacity"; from: 0.5; to: 1; duration: Theme.swapMs; easing.type: Easing.OutCubic } }
                displaced: Transition { enabled: Theme.motion > 0
                    NumberAnimation { properties: "x,y"; duration: Theme.listMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeOut } }
                delegate: Rectangle {
                    width: 293
                    height: 52
                    radius: Theme.rSm
                    color: recMouse.containsMouse ? Theme.hoverStrong : "transparent"
                    Kirigami.Icon {
                        id: recIcon
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: 32
                        height: 32
                        source: model.decoration
                    }
                    Column {
                        anchors.left: recIcon.right
                        anchors.leftMargin: 12
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        Text {
                            width: parent.width
                            text: model.display
                            elide: Text.ElideMiddle
                            font.family: Theme.font
                            font.pixelSize: 13
                            color: Theme.text1
                        }
                        Text {
                            width: parent.width
                            visible: text !== ""
                            text: model.description || ""
                            elide: Text.ElideRight
                            font.family: Theme.font
                            font.pixelSize: 11
                            color: Theme.text2
                        }
                    }
                    MouseArea {
                        id: recMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: { recent.trigger(index, "", null); panel.close() }
                    }
                }
            }
        }

        // ----------------------------------------------- search results
        Item {
            id: resultsPane
            anchors.fill: parent
            visible: panel.searching
            transform: Translate { id: resShift }

            Text {
                x: panel.side + 5
                y: 100 - height / 2
                text: "가장 일치하는 항목"
                font.family: Theme.font
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: Theme.text1
            }
            // the selection: one pill that slides to the selected row (translation; the row's ↵ glyph marks it
            // in the first frame); jumps when the results first appear
            Rectangle {
                id: selPill
                x: panel.side
                y: 122 + results.currentIndex * 60
                width: 594
                height: 56
                radius: Theme.rMd
                color: Theme.accentSoft
                visible: sm.rows.length > 0
                Behavior on y { enabled: selPill.visible && Theme.motion > 0
                    NumberAnimation { duration: Theme.slideMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeOut } }
            }
            Column {
                id: results
                x: panel.side
                y: 122
                width: 594
                spacing: 4
                property int currentIndex: 0
                function move(d) {
                    const n = sm.rows.length
                    if (n > 0)
                        currentIndex = (currentIndex + d + n) % n
                }
                // fixed slots (the most rows that fit), filled from sm.rows: typing changes the rows' content
                // instead of destroying and building every row per key (ResultRow swaps the content in place)
                Repeater {
                    model: sm.maxRows + 1
                    delegate: ResultRow {
                        required property int index
                        readonly property var r: sm.rows[index]
                        visible: r !== undefined
                        width: 594
                        height: 56
                        title: r ? r.title : ""
                        subtitle: r ? r.subtitle : ""
                        glyph: r ? r.glyph : ""
                        icon: r ? r.icon : ""
                        delay: index * Theme.staggerMs
                        selected: index === results.currentIndex
                        selectionDrawn: true
                        onClicked: sm.activate(index)
                        onHovered: results.currentIndex = index
                    }
                }
            }
        }
        // ----------------------------------------------- footer: user + power
        Rectangle {
            id: footer
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 1
            height: 56
            color: Qt.rgba(0, 0, 0, 0.03)
            bottomLeftRadius: panel.radius - 1
            bottomRightRadius: panel.radius - 1
            Rectangle {
                anchors.top: parent.top
                width: parent.width
                height: 1
                color: Qt.rgba(1, 1, 1, Theme.dark ? 0.06 : 0.5)
            }
            Rectangle {
                id: avatar
                x: 27
                anchors.verticalCenter: parent.verticalCenter
                width: 28
                height: 28
                radius: 14
                color: "#5A606B"
                clip: true
                Text {
                    anchors.centerIn: parent
                    visible: face.status !== Image.Ready
                    text: (kuser.fullName || kuser.loginName || "?").charAt(0).toUpperCase()
                    font.family: Theme.font
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    color: "#FFFFFF"
                }
                Image {
                    id: face
                    anchors.fill: parent
                    source: kuser.faceIconUrl
                    sourceSize: Qt.size(56, 56)
                    fillMode: Image.PreserveAspectCrop
                    visible: status === Image.Ready
                }
            }
            Text {
                anchors.left: avatar.right
                anchors.leftMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                text: kuser.fullName || kuser.loginName
                font.family: Theme.font
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: Theme.text1
            }
            Rectangle {
                id: powerBtn
                anchors.right: parent.right
                anchors.rightMargin: 19
                anchors.verticalCenter: parent.verticalCenter
                width: 32
                height: 32
                radius: Theme.rSm
                color: powerMouse.containsMouse || powerMenu.visible ? Theme.hoverStrong : "transparent"
                Glyph { anchors.centerIn: parent; name: "power"; size: 16 }
                MouseArea {
                    id: powerMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    // a Tab stop: Enter / Space open the menu (nothing in it is highlighted yet, so a held or repeated
                    // Enter cannot pick an action; ↓ then Enter does), ↑ goes back to 고정됨, Tab to the search field
                    onActiveFocusChanged: Theme.focusRing(powerBtn, activeFocus)
                    KeyNavigation.tab: search.input
                    KeyNavigation.backtab: grid
                    Keys.onPressed: (e) => {
                        if (Theme.isActivate(e)) { if (!e.isAutoRepeat) clicked(null) }
                        else if (e.key === Qt.Key_Up || e.key === Qt.Key_Left) { if (!panel.searching) grid.enter(grid.cur); else search.focusInput() }
                        else { panel.typeAhead(e); return }
                        e.accepted = true
                    }
                    onClicked: {
                        // above the button, right-aligned with it
                        powerMenu.openAt(panel.x + panel.panelWidth - 12, panel.y + panel.panelHeight - 52, true)
                    }
                }
            }
        }
    }

    PowerMenu {
        id: powerMenu
        onActionTaken: panel.close()
        // keep Start open while its own menu is up
        onAboutToShow: panel.autoClose = false
        onClosed: { panel.autoClose = true; giveBack(panel) }
    }
}
