// 하는 일: 시작 메뉴 패널이에요 (검색 칸, 고정됨, 추천, 모든 앱, 검색 결과, 사용자와 전원 단추).
// 부르는 곳: plasmoids/org.delayos.start/contents/ui/main.qml (LazyPopup).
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
    // 한글을 조합하는 중인 글자는 text 에 아직 없어요. 그래서 text 가 아니라 displayText 를 봐요
    readonly property bool searching: search.input.displayText.trim().length > 0
    readonly property int side: 23     // (640 - 594) / 2

    // 모든 앱 (Windows 11 style list in this popup instead of 고정됨/추천); Start always opens on 고정됨
    property bool allApps: false
    property bool allAppsBuilt: false   // the list's Loader: made the first time 모든 앱 is opened, then kept
    property var applet: null           // the PlasmoidItem (main.qml), for the list's RootModel

    onAboutToShow: {
        search.clear()
        results.currentIndex = 0
        grid.cur = 0
        allApps = false
        if (allList.item) allList.item.reset()
    }
    // 추천 is read again when Start has closed, not when it opens: the refresh is a query of the activity
    // database and a rebuild of the grid on this (the GUI) thread, and it sat in front of every open's first
    // frame. The model also follows files opened meanwhile by itself.
    // 주의(성능): 이걸 바꾸면 느려져요 — 추천은 닫을 때 읽어요. 열 때 읽으면 활동 DB 조회가 매번 첫 프레임 앞을 막아요
    onClosed: recent.refresh()
    onShownChanged: if (shown) { search.focusInput(); hidRun.exec(hidCmd) }

    // 고정됨/추천 <-> 모든 앱 <-> results: the pane that comes is drawn in the frame of the key and settles from
    // 50 % opacity and 6 px lower (opacity + translation); the pane that goes is hidden at once
    onSearchingChanged: swapPane()
    onAllAppsChanged: swapPane()
    function swapPane() {
        paneIn.stop()
        home.opacity = 1; resultsPane.opacity = 1; allPane.opacity = 1; homeShift.y = 0; resShift.y = 0; allShift.y = 0
        if (!shown || Theme.motion <= 0) return
        paneIn.pane = searching ? resultsPane : allApps ? allPane : home
        paneIn.tr = searching ? resShift : allApps ? allShift : homeShift
        paneIn.start()
    }
    // 모든 앱: the list is built here the first time (not when Start opens), later only checked for changes
    function showAllApps(withKeys) {
        if (allAppsBuilt && allList.item) allList.item.refresh()
        allAppsBuilt = true                 // Loader active: builds and fills the list once
        allApps = true
        if (withKeys && allList.item) allList.item.enter()
        else search.focusInput()
    }
    function showHome() {
        allApps = false
        search.focusInput()
    }
    function focusSearch() { search.focusInput() }
    // Tab / Shift+Tab out of the 모든 앱 list: on to the power button, back to 뒤로
    function tabOut(forward) {
        if (forward) powerMouse.forceActiveFocus(Qt.TabFocusReason)
        else backMouse.forceActiveFocus(Qt.BacktabFocusReason)
    }
    function enterAllList() {
        if (allList.item) allList.item.enter()
        else search.focusInput()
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
    // 앱 지원 (delay-welcome) hides the entries of the app support that was not chosen with a NoDisplay copy in
    // ~/.local/share/applications; the favorites model still finds the system file, so they are left out here
    property var hiddenPins: []
    readonly property string hidCmd: "grep -l '^X-DelayOS-HiddenBy=delay-welcome' \"$HOME\"/.local/share/applications/*.desktop 2>/dev/null; true"
    Runner {
        id: hidRun
        onFinished: (cmd, code, out) => {
            const h = out.split("\n").filter(l => l).map(l => l.replace(/^.*\//, ""))
            if (String(h) !== String(panel.hiddenPins)) { panel.hiddenPins = h; panel.resolvePinned() }
        }
        Component.onCompleted: exec(panel.hidCmd)
    }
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
                if (hiddenPins.indexOf(cands[i]) >= 0) break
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
        // in 모든 앱: Esc first closes the letter grid, then goes back to 고정됨; then it closes Start
        Keys.onEscapePressed: {
            if (panel.allApps && !panel.searching) {
                if (!(allList.item && allList.item.closeJump()))
                    panel.showHome()
            } else panel.close()
        }

        SearchField {
            id: search
            x: panel.side
            y: 16
            width: 594
            height: 43
            placeholder: Tr.t("앱, 파일, 웹 검색")
            focus: true
            onTextChanged: results.currentIndex = 0
            onAccepted: if (panel.searching) sm.activate(results.currentIndex)
            // searching: ↓ ↑ Tab move the result selection. On the home pane ↓ goes into 고정됨 and Tab to 모든 앱
            // (then 고정됨, the power button and back here), so Start can be used without the mouse
            // (in 모든 앱 ↓ goes into the list and Tab to 뒤로)
            input.Keys.onDownPressed: panel.searching ? results.move(1) : panel.allApps ? panel.enterAllList() : grid.enter(0)
            input.Keys.onUpPressed: if (panel.searching) results.move(-1)
            input.Keys.onTabPressed: panel.searching ? results.move(1) : (panel.allApps ? backMouse : chipMouse).forceActiveFocus(Qt.TabFocusReason)
            input.Keys.onBacktabPressed: if (!panel.searching) powerMouse.forceActiveFocus(Qt.BacktabFocusReason)
        }

        // ----------------------------------------------- home: 고정됨 + 추천
        Item {
            id: home
            anchors.fill: parent
            visible: !panel.searching && !panel.allApps
            transform: Translate { id: homeShift }

            Text {
                x: panel.side + 5
                y: 100 - height / 2
                text: Tr.t("고정됨")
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
                        text: Tr.t("모든 앱")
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
                    // the 모든 앱 list in this popup (the full-screen org.delayos.allapps grid stays for its own
                    // shortcut / `delay-shell show allapps`); from the keyboard the keys go into the list
                    // "grid" (설정 › 개인 설정 › 시작; the Korean ISO's default): the full-screen grid instead
                    onClicked: (mouse) => { if (panel.applet && panel.applet.allAppsStyle === "grid") { panel.close(); ShellBus.show("allapps") } else panel.showAllApps(!mouse) }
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
                // a short screen (1366x768 at 200 %) has room for one row only: rows that would run under the footer are
                // left out (모든 앱 still lists them); search, pins and the footer always stay visible
                readonly property int shown: Math.min(tiles.count, 6 * Math.max(1, Math.floor((panel.panelHeight - 56 - 124) / 97)))
                activeFocusOnTab: true
                KeyNavigation.tab: powerMouse
                KeyNavigation.backtab: chipMouse
                function tile(i) { const t = tiles.itemAt(i); return t ? t.box : null }
                function enter(i) {
                    if (shown === 0) return
                    cur = Math.max(0, Math.min(shown - 1, i))
                    forceActiveFocus(Qt.TabFocusReason)
                }
                function go(i) {
                    if (i < 0 || i >= shown || i === cur) return
                    Theme.focusRing(tile(cur), false)
                    cur = i
                    Theme.focusRing(tile(cur), true)
                }
                onActiveFocusChanged: {
                    if (cur >= shown) cur = 0
                    Theme.focusRing(tile(cur), activeFocus)
                }
                Keys.onPressed: (e) => {
                    const n = shown, c = columns, row = Math.floor(cur / c), last = Math.floor((n - 1) / c)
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
                        visible: index < grid.shown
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
                text: Tr.t("추천")
                visible: recentGrid.visible   // no room on a short screen: the heading goes with the list
                font.family: Theme.font
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: Theme.text1
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 414 - height / 2
                visible: recentGrid.visible && recentGrid.count === 0
                text: Tr.t("파일을 열면 여기에 표시됩니다.")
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

        // ----------------------------------------------- 모든 앱: title, 뒤로, the alphabetical list
        Item {
            id: allPane
            anchors.fill: parent
            visible: !panel.searching && panel.allApps
            transform: Translate { id: allShift }

            Text {
                x: panel.side + 5
                y: 100 - height / 2
                text: Tr.t("모든 앱")
                font.family: Theme.font
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: Theme.text1
            }
            // same chip as 모든 앱 on 고정됨, chevron in front
            Rectangle {
                id: backChip
                x: panel.side + 594 - width
                y: 87
                width: backRow.implicitWidth + 22
                height: 26
                radius: 13
                color: backMouse.containsMouse ? Qt.rgba(1, 1, 1, Theme.dark ? 0.18 : 0.9) : Qt.rgba(1, 1, 1, Theme.dark ? 0.12 : 0.6)
                Row {
                    id: backRow
                    anchors.centerIn: parent
                    spacing: 4
                    Glyph { name: "chevron-left"; size: 12; anchors.verticalCenter: parent.verticalCenter }
                    Text {
                        text: Tr.t("뒤로")
                        font.family: Theme.font
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        color: Theme.text1
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                MouseArea {
                    id: backMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onActiveFocusChanged: Theme.focusRing(backChip, activeFocus)
                    KeyNavigation.backtab: search.input
                    KeyNavigation.up: search.input
                    Keys.onPressed: (e) => {
                        if (Theme.isActivate(e)) { if (!e.isAutoRepeat) clicked(null) }
                        else if (e.key === Qt.Key_Tab || e.key === Qt.Key_Down) panel.enterAllList()
                        else { panel.typeAhead(e); return }
                        e.accepted = true
                    }
                    onClicked: panel.showHome()
                }
            }
            // built the first time 모든 앱 is opened (Start opens without it), then kept for later opens
            // 주의(성능): 이걸 바꾸면 느려져요 — 모든 앱 목록은 처음 누를 때만 만들어요. 시작 메뉴를 열 때 같이 만들면 여는 게 늦어져요
            Loader {
                id: allList
                x: panel.side
                y: 118
                width: 594 + 6                  // the scroll bar sits in the right margin
                height: Math.max(0, panel.panelHeight - 56 - 4 - y)
                active: panel.allAppsBuilt
                sourceComponent: Component {
                    AllAppsList { host: panel; applet: panel.applet }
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
                text: Tr.t("가장 일치하는 항목")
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
                // 주의(성능): 이걸 바꾸면 느려져요 — 줄 수는 고정이고 내용만 바꿔요. sm.rows 를 모델로 쓰면 키마다 모든 줄을 부수고 새로 만들어요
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
            // the person's name and picture: a button to 설정 > 계정, as in Windows' Start menu
            Rectangle {
                id: userBtn
                x: 19
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(userName.x + userName.implicitWidth - x + 10, powerBtn.x - x - 8)
                height: 40
                radius: Theme.rSm
                color: userMouse.containsMouse ? Theme.hoverStrong : "transparent"
                MouseArea {
                    id: userMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    activeFocusOnTab: true
                    onActiveFocusChanged: Theme.focusRing(userBtn, activeFocus)
                    Keys.onPressed: (e) => { if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Space) { panel.launchCmd("delay-settings accounts"); e.accepted = true } }
                    onClicked: panel.launchCmd("delay-settings accounts")
                }
            }
            Rectangle {
                id: avatar
                x: 27
                anchors.verticalCenter: parent.verticalCenter
                width: 28
                height: 28
                radius: 14
                color: "#5E5E66"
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
                id: userName
                anchors.left: avatar.right
                anchors.leftMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, powerBtn.x - x - 16)
                elide: Text.ElideRight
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
                        else if (e.key === Qt.Key_Up || e.key === Qt.Key_Left) { if (panel.searching) search.focusInput(); else if (panel.allApps) panel.enterAllList(); else grid.enter(grid.cur) }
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
