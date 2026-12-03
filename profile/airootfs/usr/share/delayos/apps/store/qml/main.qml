import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import QtQuick.Controls.Basic as C
import DelayUI
import DelaySys

// DelayOS Store (§9.8)
Window {
    id: win
    width: Math.min(1180, Screen.desktopAvailableWidth - 40)
    height: Math.min(810, Screen.desktopAvailableHeight - 40)
    minimumWidth: 820; minimumHeight: 560
    visible: true
    title: "DelayOS Store"
    color: Theme.windowBg

    property string view: "home"         // home | browse | games | installed | wingames | macapps | linuxapps | search | app
    property string prevView: "home"
    property string category: "popular"
    property string query: ""
    property string appId: ""
    property var homeData: null
    property string gameId: ""          // 게임 page: game whose detail panel is open (GamesPage.qml)
    property var winData: null           // storeback.wingames(): Windows games page (only with a Windows install + helper)
    readonly property bool hasWin: !!winData && winData.available === true
    function loadWin() { call("storeback.wingames", [], function(r) { if (r && r.games && !win.same(r, win.winData)) win.winData = r }) }
    // No route to the internet: the catalog on disk is shown as always, and the note at the bottom left says so.
    // Asked at start, when the window gets the focus and when the page changes (reads /proc, no traffic).
    property bool offline: false
    // installed as 최소 (delay-edition status): the home page offers "추천 구성 다시 설치" (EditionBanner.qml, docs/ko/install-edition.md)
    property string edition: "full"
    function loadEdition() { call("storeback.edition", [], function(r) { if (r && r.edition) win.edition = r.edition }) }
    function restoreFull() { var j = Object.assign({}, store.jobs); j["__edition__"] = { frac: 0, text: "대기 중" }; store.jobs = j; installer.restoreFull() }
    function checkNet() { call("storeback.online", [], function(r) { win.offline = !!r && r.online === false }) }
    onActiveChanged: if (active) checkNet()
    Connections { target: win; function onViewChanged() { win.checkNet() } }

    function call(name, args, cb) {
        sys.call(name, args || [], function(s) {
            var r = null
            try { r = JSON.parse(s) } catch (e) {}
            if (r && r.error) console.warn("[store]", name, r.error)
            if (cb) cb(r)
        })
    }
    function openApp(a) { if (view !== "app") prevView = view; appId = a.id; view = "app" }
    function back() { view = prevView === "app" ? "home" : prevView }
    function handleArgs(a) {
        if (!a || !a.length) return
        if (a[0] !== "--search") search.text = ""       // a second launch can arrive while a search is shown
        if (a[0] === "--installed" || a[0] === "--updates") view = "installed"
        else if (a[0] === "--windows") view = "wingames"
        else if (a[0] === "--games") { gameId = a.length > 1 ? a[1] : ""; view = "games" }
        else if (a[0] === "--mac") view = "macapps"
        else if (a[0] === "--linux") view = "linuxapps"
        else if (a[0] === "--search" && a.length > 1) search.text = a[1]
        else if (a[0].indexOf("-") !== 0) { appId = a[0].replace(/^appstream:\/*/, "").replace(/\.desktop$/, ""); view = "app" }
    }

    // ---- shared store state --------------------------------------------------
    QtObject {
        id: store
        property var jobs: ({})            // id -> {frac, text}
        property var inst: ({ flatpak: [], repo: [] })
        property var override: ({})        // id -> bool after install/remove
        property var keySrc: ({})          // id -> app (for finished handling)
        property var removing: ({})        // id -> true while its job is a removal (the job text changes with progress)
        function isInstalled(a) {
            if (!a || !a.id) return false
            if (override[a.id] !== undefined) return override[a.id]
            if (a.installed !== undefined) return a.installed
            return a.source === "flathub" ? inst.flatpak.indexOf((a.pkg || "").toLowerCase()) >= 0 : inst.repo.indexOf(a.pkg) >= 0
        }
        function install(a) {
            if (installer.busy(a.id)) return       // already queued or running: a second job for the key is dropped by the installer
            keySrc[a.id] = a
            delete removing[a.id]
            var j = Object.assign({}, jobs); j[a.id] = { frac: 0, text: "대기 중" }; jobs = j
            installer.install(a.id, a.source, a.pkg)
        }
        function remove(a) {
            if (installer.busy(a.id)) return       // removing while it installs would mark it "제거됨" when the install ends
            keySrc[a.id] = a
            removing[a.id] = true
            var j = Object.assign({}, jobs); j[a.id] = { frac: 0, text: "제거 중" }; jobs = j
            installer.remove(a.id, a.source, a.pkg)
        }
        function removeAny(a) {
            if (a.source === "flathub" && a.alt && inst.flatpak.indexOf((a.pkg || "").toLowerCase()) < 0) remove(Object.assign({}, a, { source: a.alt.source, pkg: a.alt.pkg }))
            else remove(a)
        }
        function launch(a) { win.call("storeback.launch_argv", [a.id, a.source, a.pkg], function(argv) { if (argv) sys.detach(argv) }) }
        function refreshInstalled() { win.call("storeback.installed_ids", [], function(r) { if (r && r.flatpak) store.inst = r }) }
    }
    Connections {
        target: installer
        function onProgress(key, frac, text) { var j = Object.assign({}, store.jobs); j[key] = { frac: frac, text: store.removing[key] ? "제거 중" : text }; store.jobs = j }
        function onFinished(key, ok, msg) {
            var j = Object.assign({}, store.jobs)
            // not the job text: the installer's own "대기 중" replaced "제거 중" at once, so every removal
            // ended as "설치 완료" and the app stayed marked as installed
            var wasRemove = store.removing[key] === true
            delete store.removing[key]
            delete j[key]; store.jobs = j
            store.refreshInstalled()       // removeAny() picks Flathub or the repository package from this list
            if (key === "__edition__") { win.loadEdition(); win.call("storeback.home", [], function(r) { if (r && r.essentials) win.homeData = r }); toast.show(ok ? "추천 구성을 설치했습니다" : "추천 구성을 설치하지 못했습니다" + (msg ? ": " + msg.substr(0, 60) : ""), ok ? "g:check" : "g:cross"); return }
            if (key === "__update__") { toast.show(ok ? "앱을 모두 업데이트했습니다" : "업데이트하지 못했습니다", ok ? "g:check" : "g:cross"); return }
            var a = store.keySrc[key]
            if (ok) {
                var o = Object.assign({}, store.override)
                o[key] = !wasRemove; store.override = o
                toast.show((a ? a.name : key) + (o[key] ? " 설치 완료" : " 제거됨"), "g:check")
            } else toast.show("작업을 완료하지 못했습니다" + (msg ? ": " + msg.substr(0, 60) : ""), "g:cross")
        }
    }
    Component.onCompleted: {
        var _ac = sys.accent(); if (_ac) Theme.accent = _ac; Theme.dark = sys.dark()
        store.refreshInstalled()
        loadEdition()
        loadWin()
        checkNet()
        call("storeback.home", [], function(r) { if (r && r.essentials) win.homeData = r })
        handleArgs(appArgs)
    }
    Connections {
        target: sys
        function onAccentChanged(a) { if (a) Theme.accent = a }
        function onDarkChanged(d) { Theme.dark = d }
        function onActivated(a) { win.closeWhenIdle = false; win.visible = true; win.handleArgs(a); win.raise(); win.requestActivate() }
    }
    // Closing the window while something installs ended the Store and with it the job (pacman under pkexec
    // stopped halfway, a Flatpak pull cut off). The window asks now; 창 닫기 only hides it, the jobs run to
    // their end and the Store quits by itself after the last one. Opening the Store again shows the window.
    property bool closeWhenIdle: false
    property bool lxBusy: false          // 다른 리눅스 앱 (LinuxPage.qml): a delay-linuxapp job runs under this Store
    function busyNow() { return installer.active || lxBusy }
    function quitIfIdle() { if (closeWhenIdle && !busyNow()) Qt.quit() }
    onClosing: (close) => {
        if (!busyNow()) return
        close.accepted = false
        quitDlg.open()
    }
    onLxBusyChanged: quitIfIdle()
    Connections { target: installer; function onQueueChanged() { win.quitIfIdle() } }

    // ---- sidebar (230) --------------------------------------------------------
    Item {
        id: side
        width: 230; height: parent.height
        Row {
            x: 16; y: 20; spacing: 10
            Rectangle {
                width: 36; height: 36; radius: Theme.rSm
                gradient: Gradient { GradientStop { position: 0; color: "#8B5CF6" } GradientStop { position: 1; color: "#5B21B6" } }
                border.width: 1; border.color: Qt.rgba(1,1,1,0.18)
                SIcon { anchors.centerIn: parent; name: "g:bag"; size: 20; tint: "white" }
                SText { anchors.centerIn: parent; anchors.verticalCenterOffset: 2; text: "T"; color: "white"; font.pixelSize: 10; font.weight: Font.Bold }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                SText { text: "DelayOS"; font.pixelSize: 15; font.weight: Font.DemiBold }
                SText { text: "Store"; role: "sub"; font.pixelSize: 12 }
            }
        }
        Column {
            x: 14; y: 76; spacing: 6
            Repeater {
                model: [{ id: "home", label: "홈", icon: "go-home" }, { id: "browse", label: "둘러보기", icon: "view-app-grid-symbolic" }, { id: "games", label: "게임", icon: "g:gamepad" }, { id: "installed", label: "설치됨", icon: "view-list-details" }]
                       .concat(win.hasWin ? [{ id: "wingames", label: "Windows 게임", icon: "g:gamepad" }] : [])
                       .concat([{ id: "macapps", label: "Mac 앱", icon: "g:mac" }, { id: "linuxapps", label: "다른 리눅스 앱", icon: "g:terminal" }])
                Rectangle {
                    id: navItem
                    readonly property bool sel: win.view === modelData.id || (modelData.id === "home" && (win.view === "search") && false)
                    width: 202; height: 40; radius: 20
                    gradient: sel ? selGrad : null
                    color: sel ? "transparent" : (nma.containsMouse ? Qt.rgba(1,1,1, Theme.dark ? 0.05 : 0) : "transparent")
                    Gradient { id: selGrad; orientation: Gradient.Horizontal; GradientStop { position: 0; color: Qt.darker(Theme.accent, 1.45) } GradientStop { position: 1; color: Theme.accent } }
                    Row {
                        x: 16; anchors.verticalCenter: parent.verticalCenter; spacing: 10
                        SIcon { name: modelData.icon; size: 15; tint: parent.parent.sel ? "white" : Theme.text2; anchors.verticalCenter: parent.verticalCenter }
                        SText { text: modelData.label; color: parent.parent.sel ? "white" : Theme.text1; font.weight: parent.parent.sel ? Font.DemiBold : Font.Normal; anchors.verticalCenter: parent.verticalCenter }
                    }
                    MouseArea { id: nma; anchors.fill: parent; hoverEnabled: true; onClicked: parent.pick() }
                    function pick() { search.text = ""; win.view = modelData.id }
                    // keyboard: Tab / ↑ ↓ through the sections, Space / Enter open one
                    activeFocusOnTab: true
                    onActiveFocusChanged: Theme.focusRing(navItem, activeFocus)
                    Keys.onPressed: (e) => {
                        if (Theme.isActivate(e)) navItem.pick()
                        else if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) Theme.focusStep(navItem, e.key === Qt.Key_Down)
                        else return
                        e.accepted = true
                    }
                }
            }
        }
        Rectangle {
            x: 14; width: 202
            anchors.bottom: parent.bottom; anchors.bottomMargin: 14
            height: footTxt.implicitHeight + 24; radius: Theme.rMd; color: Theme.card
            SText { id: footTxt; x: 12; y: 12; width: parent.width - 24; text: win.offline ? "인터넷에 연결되어 있지 않아요. 저장된 목록을 보여 드리고, 설치와 업데이트는 연결한 뒤에 할 수 있어요." : "Flathub와 앱 제작자가 제공하는 앱입니다."; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap }
        }
    }

    // ---- content ---------------------------------------------------------------
    Item {
        id: content
        anchors.left: side.right; anchors.right: parent.right
        anchors.top: parent.top; anchors.bottom: parent.bottom
        anchors.rightMargin: 14

        SField {
            id: search
            y: 14
            width: parent.width; implicitHeight: 36
            radius: Theme.rSm
            placeholder: "앱 및 게임 검색"
            fontSize: 13
            border.color: query.length > 0 || input.activeFocus ? Theme.accent : Theme.fieldBorder
            onQueryChanged: searchTimer.restart()
            Timer { id: searchTimer; interval: 250; onTriggered: { if (search.query.trim().length) { win.query = search.query.trim(); win.view = "search" } else if (win.view === "search") win.view = "home" } }
        }
        // Every page is built at its first visit and then only hidden (홈 and 게임 since round 5, the others
        // since the app round). A page that is shown again starts as a new one would (scrolled to the top,
        // filters cleared) and asks for its data again; the answer only replaces what is shown when it
        // differs, so an unchanged list is not built again.
        KeptPage { view: "browse"; sourceComponent: browsePage }
        KeptPage { view: "installed"; sourceComponent: installedPage }
        KeptPage { view: "wingames"; sourceComponent: winPage }
        KeptPage { view: "macapps"; sourceComponent: macPage }
        KeptPage { view: "linuxapps"; sourceComponent: linuxPage }
        KeptPage { view: "search"; sourceComponent: searchPage }
        KeptPage { view: "app"; sourceComponent: appPage }
        // 홈 and 게임 are the two heavy pages (about 33 and 26 ms to build) and were rebuilt at every return.
        Loader {
            anchors.fill: parent
            anchors.topMargin: 62
            active: false
            id: homeL
            visible: win.view === "home"
            sourceComponent: homePage
            TPageIn { target: homeL }
            onVisibleChanged: if (visible) active = true
            Component.onCompleted: if (visible) active = true
        }
        Loader {
            anchors.fill: parent
            anchors.topMargin: 62
            active: false
            id: gamesL
            visible: win.view === "games"
            sourceComponent: gamesPage
            TPageIn { target: gamesL }
            // the page asks for the catalog when it is created; a kept page asks again whenever it is shown
            onVisibleChanged: if (visible) { if (active) gstore.reload(); else active = true }
            Component.onCompleted: if (visible) active = true
        }
        // install banner (§9.8 state 3)
        Rectangle {
            id: installBanner
            visible: installer.active
            // rises 12 px into place while it fades up from 35 % (Theme.fastMs; there at once with motion off)
            transform: Translate { id: bannerShift }
            SAppear { id: bannerIn; target: installBanner; shift: bannerShift; dy: 12; duration: Theme.fastMs }
            onVisibleChanged: if (visible) bannerIn.play()
            anchors.bottom: parent.bottom; anchors.bottomMargin: 10
            width: parent.width; height: 36; radius: Theme.rSm
            color: Theme.glassDark
            border.width: 1; border.color: Theme.rim
            SText { x: 14; anchors.verticalCenter: parent.verticalCenter; text: "앱을 설치하고 있습니다. 계속 둘러보셔도 됩니다."; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        SToast { id: toast; bottomMargin: 56 }
        SDialog {
            id: quitDlg
            parent: win.contentItem
            title: "설치 중인 앱이 있습니다"
            text: "창을 닫아도 설치는 끝까지 진행되고, 모두 끝나면 Store가 저절로 종료됩니다."
            acceptText: "창 닫기"
            rejectText: "계속 보기"
            cardWidth: 420
            onAccepted: { close(); win.closeWhenIdle = true; win.visible = false }
        }
        // 게임 catalog state shared by the 게임 page and the search results (storegames.py)
        GameStore { id: gstore }
    }

    // ---- pages -------------------------------------------------------------------
    component CardGrid: Flow {
        id: cg
        property var apps: []
        property bool showDev: false
        spacing: 12
        // Not drawn while it is outside the scrolled view (plus a screen of margin): the home page holds
        // 50+ cards and the scene graph drew all of them on every scroll frame (slow frames in the VM).
        // Opacity 0 keeps the layout (a hidden item would collapse the Column) and the renderer skips it.
        property Flickable fl: null
        Component.onCompleted: { var p = parent; while (p && p.contentY === undefined) p = p.parent; fl = p }
        readonly property bool inView: {
            if (!fl || !fl.contentItem) return true
            var top = cg.mapToItem(fl.contentItem, 0, 0).y
            return top + cg.height > fl.contentY - fl.height && top < fl.contentY + 2 * fl.height
        }
        // `fade`: what SAppear animates when the cards arrive (opacity itself is bound to inView)
        property real fade: 1
        opacity: inView ? fade : 0
        Repeater { model: cg.apps; AppCard { app: modelData; showDev: cg.showDev; width: Math.floor((cg.width - 36 - 6) / 4); onOpen: win.openApp(modelData) } }
    }
    // 둘러보기 grows by 40 cards while scrolling. One grid fed with apps.slice(0, shown) built every card
    // again at each step (40, 80, 120 ... cards); here the cards sit in blocks of 40 (ten full rows of
    // four, so the rows line up as in one grid) and a step only builds the new block.
    component ChunkGrid: Column {
        id: chg
        property var apps: []
        property int shown: 40
        property bool showDev: false
        spacing: 12
        Repeater {
            model: Math.ceil(chg.apps.length / 40)
            CardGrid {
                readonly property bool on: index * 40 < chg.shown
                width: chg.width; showDev: chg.showDev
                visible: on
                apps: on ? chg.apps.slice(index * 40, index * 40 + 40) : []
            }
        }
    }
    component KeptPage: Loader {
        id: kp
        property string view
        anchors.fill: parent
        anchors.topMargin: 62
        active: false
        visible: win.view === view
        onVisibleChanged: if (visible) { if (active) { if (item && item.reshow) item.reshow() } else active = true }
        TPageIn { target: kp }
        Component.onCompleted: if (visible) active = true
    }
    function same(a, b) { return JSON.stringify(a) === JSON.stringify(b) }
    component Chips: Flow {
        property string current: ""
        signal picked(string id)
        spacing: 8
        Repeater {
            model: win.homeData ? win.homeData.categories : []
            Rectangle {
                readonly property bool sel: parent.current === modelData.id
                height: 32; radius: 16
                width: chipRow.implicitWidth + 26
                color: sel ? Theme.accentSoft : (cma.containsMouse ? Theme.cardHover : Theme.card)
                border.width: sel ? 1 : 0; border.color: Theme.accentBorder
                Row {
                    id: chipRow; anchors.centerIn: parent; spacing: 6
                    SIcon { anchors.verticalCenter: parent.verticalCenter; size: 13
                        name: ({ popular: "starred-symbolic", trending: "go-up", Game: "g:gamepad", Office: "document-edit", Graphics: "insert-image", AudioVideo: "media-playback-start", Network: "g:web", Education: "g:lang", Development: "g:terminal", Utility: "configure" })[modelData.id] || "tag" }
                    SText { text: modelData.label; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter }
                }
                MouseArea { id: cma; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, cma); anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: parent.parent.picked(modelData.id) }
            }
        }
    }
    component Scroller: Flickable {
        default property alias body: col.data
        property alias column: col
        contentHeight: col.implicitHeight + 70
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        C.ScrollBar.vertical: C.ScrollBar { contentItem: Rectangle { implicitWidth: 4; radius: 2; color: Qt.rgba(0.5,0.5,0.5,0.4) } }
        Column { id: col; width: content.width; spacing: 14 }
    }

    Component {
        id: homePage
        Scroller {
            id: hp
            // The catalog answer arrives after the page is shown (spinner first): the cards that come with it
            // fade up from 35 % instead of popping in. Not when the page is built with the answer already there.
            property bool armed: false
            Component.onCompleted: Qt.callLater(function() { hp.armed = true })
            Connections { target: win; function onHomeDataChanged() { if (hp.armed && win.homeData) essIn.play() } }
            SAppear { id: essIn; target: essGrid; prop: "fade" }
            EditionBanner { width: content.width }
            Hero { width: content.width }
            Chips { width: content.width; onPicked: (id) => { win.category = id; win.view = "browse" } }
            Item { width: content.width; height: 40
                Row { anchors.bottom: parent.bottom; spacing: 10
                    SText { text: "필수 앱"; font.pixelSize: 17; font.weight: Font.DemiBold }
                    SText { text: "대부분의 사람이 가장 먼저 설치하는 앱 12개. 클릭 한 번이면 됩니다."; role: "sub"; font.pixelSize: 12; anchors.baseline: parent.children[0].baseline } }
                SText { anchors.right: parent.right; anchors.bottom: parent.bottom; text: "모두 보기 ›"; color: Theme.accent; font.pixelSize: 12; font.weight: Font.DemiBold
                    MouseArea { id: popularMa; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, popularMa); anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { win.category = "popular"; win.view = "browse" } } }
            }
            SSpinner { visible: !win.homeData; size: 28; anchors.horizontalCenter: parent.horizontalCenter }
            CardGrid { id: essGrid; width: content.width; apps: win.homeData ? win.homeData.essentials : [] }
            Repeater {
                model: win.homeData ? win.homeData.rows : []
                Column {
                    id: catRow
                    width: content.width; spacing: 10
                    SAppear { id: rowIn; target: catRow }
                    Component.onCompleted: if (hp.armed) rowIn.play()
                    Item { width: parent.width; height: 34
                        SText { anchors.bottom: parent.bottom; text: modelData.label; font.pixelSize: 17; font.weight: Font.DemiBold }
                        SText { anchors.right: parent.right; anchors.bottom: parent.bottom; text: "모두 보기 ›"; color: Theme.accent; font.pixelSize: 12; font.weight: Font.DemiBold
                            MouseArea { id: categoryMa; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, categoryMa); anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { win.category = modelData.id; win.view = "browse" } } } }
                    CardGrid { width: parent.width; apps: modelData.apps }
                }
            }
        }
    }
    Component {
        id: browsePage
        Scroller {
            id: bp
            property var apps: []
            property bool loading: true
            property int shown: 40
            property string loaded: ""
            function load() {
                loading = true; shown = 40
                var c = win.category
                win.call("storeback.category", [c], function(r) {
                    if (c !== win.category) return      // an older answer (게임, then quickly 오피스): the newer call fills the page
                    bp.loading = false; bp.loaded = c; if (r && r.apps && !win.same(r.apps, bp.apps)) { bp.apps = r.apps; gridIn.play() } })
            }
            // a category's cards (first answer, another chip) fade up in place; the quiet refresh in reshow() does not move
            SAppear { id: gridIn; target: bpGrid }
            function reshow() {
                contentY = 0; shown = 40
                if (loading) return
                var c = win.category
                if (c !== loaded) { load(); return }
                win.call("storeback.category", [c], function(r) { if (c === win.category && r && r.apps && !win.same(r.apps, bp.apps)) bp.apps = r.apps })
            }
            Component.onCompleted: load()
            // hidden: the page is shown next with the new category, as a new page would be (spinner, no old cards)
            Connections { target: win; function onCategoryChanged() { if (!bp.visible) bp.apps = []; bp.load() } }
            onContentYChanged: if (contentY + height > contentHeight - 400 && shown < apps.length) shown += 40
            SText { text: "둘러보기"; font.pixelSize: 28; font.weight: Font.DemiBold }
            Chips { width: content.width; current: win.category; onPicked: (id) => win.category = id }
            SSpinner { visible: bp.loading; size: 28; anchors.horizontalCenter: parent.horizontalCenter }
            ChunkGrid { id: bpGrid; width: content.width; showDev: true; apps: bp.apps; shown: bp.shown }
        }
    }
    Component {
        id: searchPage
        Scroller {
            id: sp
            property var res: []
            property bool loading: true
            function load() {
                loading = true
                var q = win.query
                win.call("storeback.search", [q], function(r) { if (q !== win.query) return; sp.loading = false; var v = Array.isArray(r) ? r : []; if (!win.same(v, sp.res)) { sp.res = v; resIn.play() } })
            }
            // results replaced in place while typing: the new cards fade up from 35 % (swapMs)
            SAppear { id: resIn; target: resGrid; prop: "fade" }
            function reshow() { contentY = 0 }
            Component.onCompleted: load()
            // hidden: shown next with the new query, as a new page would be (no old results meanwhile)
            Connections { target: win; function onQueryChanged() { if (!sp.visible) { sp.res = []; gres.res = [] } sp.load() } }
            SText { text: "“" + win.query + "” 검색 결과"; font.pixelSize: 22; font.weight: Font.DemiBold }
            // games first: 발로란트, 배그, 롤 ... are not in AppStream (storegames.search)
            GameResults { id: gres; width: content.width; query: win.query }
            SText { visible: gres.count > 0 && sp.res.length > 0; text: "앱"; font.pixelSize: 17; font.weight: Font.DemiBold }
            SText { visible: sp.loading; text: "불러오는 중…"; role: "sub"; font.pixelSize: 13 }
            SText { visible: !sp.loading && sp.res.length === 0 && gres.count === 0; text: "찾는 앱이 없습니다. 다른 이름으로 검색해 보세요."; role: "sub"; font.pixelSize: 13 }
            CardGrid { id: resGrid; width: content.width; showDev: true; apps: sp.res }
        }
    }
    Component {
        id: installedPage
        Scroller {
            id: ip
            property var apps: []
            property var upd: []
            property string updState: "checking"      // checking | ok | failed (offline: not "all up to date")
            property bool loading: true
            function load(quiet) {
                if (!quiet) loading = true
                win.call("storeback.installed_apps", [], function(r) { ip.loading = false; if (Array.isArray(r) && !win.same(r, ip.apps)) { ip.apps = r; if (!quiet) listIn.play() } })
                ip.updState = "checking"
                win.call("storeback.updates", [], function(r) {
                    ip.updState = Array.isArray(r) ? "ok" : "failed"
                    if (Array.isArray(r) && !win.same(r, ip.upd)) ip.upd = r })
            }
            function reshow() { contentY = 0; load(true) }
            Component.onCompleted: load()
            Connections { target: installer; function onFinished() { ip.load() } }
            Item { width: content.width; height: 40
                SText { text: "설치됨"; font.pixelSize: 28; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
                SButton { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; implicitHeight: 32
                    visible: ip.upd.length > 0; kind: "accent"; icon: "view-refresh"; text: "모두 업데이트 (" + ip.upd.length + ")"
                    busy: store.jobs["__update__"] !== undefined; onClicked: { var j = Object.assign({}, store.jobs); j["__update__"] = { frac: 0, text: "" }; store.jobs = j; installer.updateAll() } }
            }
            SText { text: ip.loading ? "불러오는 중…" : ip.upd.length ? "업데이트 " + ip.upd.length + "개를 사용할 수 있습니다" : ip.updState === "checking" ? "업데이트를 확인하는 중…" : ip.updState === "failed" ? "업데이트를 확인하지 못했습니다. 인터넷 연결을 확인하세요." : "모든 앱이 최신 상태입니다"; role: "sub"; font.pixelSize: 13 }
            // the rows in one Column (same spacing as the page) so the list that arrives fades up as one (swapMs)
            SAppear { id: listIn; target: instList }
            Column {
              id: instList
              width: content.width; spacing: 14
              Repeater {
                model: ip.apps
                Rectangle {
                    width: content.width; height: 64; radius: Theme.rMd; color: rma.containsMouse ? Theme.cardHover : Theme.card
                    readonly property var job: store.jobs[modelData.id]
                    MouseArea { id: rma; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, rma); anchors.fill: parent; hoverEnabled: true; onClicked: win.openApp(modelData) }
                    SAppIcon { x: 14; anchors.verticalCenter: parent.verticalCenter; size: 36; source: modelData.icon || "" }
                    Column { x: 62; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 300
                        SText { text: modelData.name; font.weight: Font.DemiBold; width: parent.width }
                        SText { text: (modelData.source === "flathub" ? "Flathub" : "DelayOS 저장소") + (modelData.dev ? " · " + modelData.dev : ""); role: "sub"; width: parent.width } }
                    Row { anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter; spacing: 8
                        SText { visible: !!parent.parent.job; text: parent.parent.job ? parent.parent.job.text : ""; role: "sub"; width: 160; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter }
                        SButton { text: "열기"; onClicked: store.launch(modelData) }
                        SButton { text: "제거"; visible: modelData.removable !== false; enabled: !parent.parent.job; onClicked: store.remove(modelData) } }
                }
              }
            }
        }
    }
    // "Windows 게임": anti-cheat games that only run in the real Windows of this PC (delay-winboot).
    // Shown only when a Windows install and its DelayOS helper were found (storeback.wingames).
    Component {
        id: winPage
        Scroller {
            id: wp
            readonly property var d: win.winData || ({})
            readonly property var req: d.requirements || ({})
            property string clicked: ""
            function onOff(v) { return v === true ? "켜짐" : v === false ? "꺼짐" : "확인 불가" }
            function run(flag, id) { clicked = id; unlock.restart(); sys.detach(["delay-winboot", flag, id]) }
            Timer { id: unlock; interval: 6000; onTriggered: wp.clicked = "" }
            Component.onCompleted: win.loadWin()
            function reshow() { contentY = 0; unlock.stop(); clicked = ""; win.loadWin() }

            SText { text: "Windows 게임"; font.pixelSize: 28; font.weight: Font.DemiBold }
            SText { width: content.width; visible: wp.d.available !== true; role: "sub"; font.pixelSize: 13; wrapMode: Text.Wrap; elide: Text.ElideNone
                text: "이 PC에서 Windows 또는 Windows 연동 도우미를 찾지 못했습니다. 설정 › 앱 지원 › Windows 전환에서 도우미를 먼저 설치하세요." }
            Rectangle {
                width: content.width; height: infoCol.implicitHeight + 28; radius: Theme.rMd; color: Theme.card
                Column {
                    id: infoCol
                    x: 16; y: 14; width: parent.width - 32; spacing: 6
                    SText { width: parent.width; text: "Windows로 전환해서 설치합니다. 로그인은 직접 해야 합니다."; font.pixelSize: 14; font.weight: Font.DemiBold; wrapMode: Text.Wrap; elide: Text.ElideNone }
                    SText { width: parent.width; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone; lineHeight: 1.25
                        text: "커널 안티치트 때문에 DelayOS에서 실행할 수 없는 게임입니다. '설치'를 누르면 PC가 이 컴퓨터의 Windows로 다시 시작되고, 공식 설치 파일(한국어)을 내려받아 서명을 확인한 뒤 설치를 시작합니다. 설치가 끝나면 Windows 알림 영역의 DelayOS 아이콘에서 'DelayOS로 돌아가기'를 누르세요." }
                    SText { width: parent.width; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone
                        text: "이 PC: TPM 2.0 " + wp.onOff(wp.req.tpm2) + " · Secure Boot " + wp.onOff(wp.req.secureBoot) + (wp.req.win11 === true ? " · Windows 11" : wp.req.win11 === false ? " · Windows 10" : "") }
                    SText { width: parent.width; visible: wp.d.available === true && wp.d.canInstall === false; color: "#E8BC6A"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone
                        text: "Windows에 설치된 연동 도우미가 오래되었습니다. '설치'를 누르면 업데이트 방법을 안내합니다." }
                }
            }

            SText { text: "게임"; font.pixelSize: 17; font.weight: Font.DemiBold; topPadding: 6 }
            Repeater {
                model: wp.d.games || []
                Rectangle {
                    id: grow
                    readonly property var g: modelData
                    readonly property var unmet: (g.requires || []).filter(function(r) { return r.ok === false })
                    width: content.width; height: Math.max(92, gcol.implicitHeight + 28); radius: Theme.rMd; color: Theme.card
                    SAppIcon { x: 16; y: 16; size: 44; source: grow.g.icon || ""; fallback: "delayos-winboot-game" }
                    Column {
                        id: gcol
                        x: 76; y: 14; width: parent.width - 76 - 190; spacing: 3
                        SText { width: parent.width; text: grow.g.name; font.pixelSize: 14; font.weight: Font.DemiBold }
                        SText { width: parent.width; role: "sub"; font.pixelSize: 12
                            text: [grow.g.launcher, grow.g.anticheat, grow.g.sizeGb > 0 ? "약 " + grow.g.sizeGb + "GB" : ""].filter(function(s) { return !!s }).join(" · ") }
                        SText { width: parent.width; visible: !grow.g.installed && grow.g.installable; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone
                            text: "Windows로 전환해서 설치합니다. 로그인은 직접 해야 합니다." + (grow.g.account ? " (" + grow.g.account + ")" : "") }
                        SText { width: parent.width; visible: text !== ""; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone
                            color: grow.unmet.length ? "#E8BC6A" : Theme.text2
                            text: (grow.g.requires || []).length
                                  ? grow.g.requires.map(function(r) { return r.label + " " + wp.onOff(r.ok) }).join(" · ") + " — " + grow.g.anticheatNote
                                  : (grow.g.anticheatNote || "") }
                    }
                    SButton {
                        anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                        width: 150; implicitHeight: 34; radius: Theme.rSm
                        visible: grow.g.installed || grow.g.installable
                        enabled: wp.clicked === ""
                        kind: "accent"
                        icon: grow.g.installed ? "media-playback-start" : "download"
                        text: grow.g.installed ? "플레이" : "설치"
                        onClicked: wp.run(grow.g.installed ? "--game" : "--install", grow.g.id)
                    }
                }
            }

            SText { text: "런처"; font.pixelSize: 17; font.weight: Font.DemiBold; topPadding: 6 }
            SText { width: content.width; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone
                text: "다른 Windows 게임은 런처를 설치한 뒤 Windows에서 직접 설치하세요. Steam·Epic Games·Riot·Ubisoft 게임은 설치하면 시작 메뉴의 'Windows 게임'에 자동으로 나타납니다." }
            Repeater {
                model: wp.d.launchers || []
                Rectangle {
                    id: lrow
                    readonly property var l: modelData
                    width: content.width; height: 64; radius: Theme.rMd; color: Theme.card
                    SAppIcon { x: 14; anchors.verticalCenter: parent.verticalCenter; size: 36; source: lrow.l.icon || ""; fallback: "delayos-winboot-game" }
                    Column { x: 62; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 62 - 190
                        SText { width: parent.width; text: lrow.l.name; font.weight: Font.DemiBold }
                        SText { width: parent.width; role: "sub"; font.pixelSize: 12
                            text: lrow.l.installed ? lrow.l.summary : "Windows로 전환해서 설치합니다. 로그인은 직접 해야 합니다." + (lrow.l.account ? " (" + lrow.l.account + ")" : "") } }
                    SText { visible: lrow.l.installed; anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter; text: "Windows에 설치됨"; role: "sub"; font.pixelSize: 12 }
                    SButton {
                        visible: !lrow.l.installed
                        anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                        width: 150; implicitHeight: 32; radius: Theme.rSm
                        enabled: wp.clicked === ""
                        icon: "download"
                        text: lrow.l.pageOnly ? "다운로드 페이지" : "설치"
                        onClicked: wp.run("--install-launcher", lrow.l.id)
                    }
                }
            }
        }
    }
    // "Mac 앱": Mac에서 쓰던 앱 찾기 (curated table, macback.store_view)
    Component {
        id: macPage
        MacPage { width: content.width }
    }
    // "다른 리눅스 앱": Debian / Ubuntu / Fedora apps in a container (linuxapps.py). Built at the first visit only.
    Component {
        id: linuxPage
        LinuxPage { width: content.width }
    }
    // "게임": the game catalog with an honest badge per game (DelayOS에서 바로 / Windows로 전환 / 지원 안 됨)
    Component {
        id: gamesPage
        GamesPage { width: content.width }
    }
    Component {
        id: appPage
        AppPage { width: content.width; appId: win.appId }
    }
}
