import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import QtQuick.Controls.Basic as C
import DelayUI
import DelaySys

// 딜레이스토어 (Delay Store), DelayOS's own layout:
//  - title area (56 px): back arrow when there is somewhere to go back to, the Store mark, the search field in
//    the middle, and an activity pill while something installs (it opens 라이브러리)
//  - navigation rail on the left (icon over label; the chosen one sits on an accent pill): 홈, 앱, 게임,
//    Windows 앱 (딜레이엔진), 라이브러리, then Mac 앱 and 리눅스 앱
//  - the pages on a near-opaque layer (Mica look) with a rounded top-left corner
// StoreView: the whole Store as one item. main.qml (the 딜레이스토어 window) and the 앱 tab of Delay Hub
// (apps/hub/qml/main.qml, embedded: true) both show it. Embedded: no rail and no Store mark; the sections are a
// row of tabs in the title area, and 게임 is left out (Delay Hub has no games tab).
Item {
    id: win
    property bool embedded: false
    property var startArgs: []
    readonly property bool winActive: Window.active
    onWinActiveChanged: if (winActive) { checkNet(); loadEdition() }

    property string view: "home"         // home | browse | games | windows | installed | macapps | linuxapps | search | app
    property var history: []             // the views the title area's back arrow returns to
    readonly property bool canBack: history.length > 0 && view !== "home"
    property string category: "popular"
    property string query: ""
    property string appId: ""
    property var homeData: null
    property string gameId: ""           // 게임 page: game whose detail panel is open (GamesPage.qml)
    // No route to the internet: the catalog on disk is shown as always, and a strip over the pages says so.
    // Asked at start, when the window gets the focus and when the page changes (reads /proc, no traffic).
    property bool offline: false
    function checkNet() { call("storeback.online", [], function(r) { win.offline = !!r && r.online === false }) }
    Connections { target: win; function onViewChanged() { win.checkNet() } }
    // Full or Lite (storeback.edition: /var/lib/delay/edition + whether Proton and Linux app support are there).
    // Lite: the home page offers "모두 설치 (Full로 전환)" (LiteBanner.qml), Steam and Steam games say "Proton 권장".
    property var ed: ({ edition: "full", proton: true, linux: true })
    readonly property bool lite: ed.edition === "lite"
    readonly property bool needProton: lite && ed.proton === false
    // apps whose games want Proton (Steam's Windows games, Lutris and Heroic through umu)
    readonly property var protonApps: ["com.valvesoftware.Steam", "net.lutris.Lutris", "com.heroicgameslauncher.hgl"]
    function wantsProton(id) { return win.needProton && protonApps.indexOf(id) >= 0 }
    function loadEdition() { call("storeback.edition", [], function(r) { if (r && r.edition && !win.same(r, win.ed)) win.ed = r }) }
    function installProton() {
        if (store.jobs["__proton__"] !== undefined) return
        store.setJob("__proton__", { frac: 0, text: qsTr("대기 중") })
        installer.installProton()
    }

    function call(name, args, cb) {
        sys.call(name, args || [], function(s) {
            var r = null
            try { r = JSON.parse(s) } catch (e) {}
            if (r && r.error) console.warn("[store]", name, r.error)
            if (cb) cb(r)
        })
    }
    // ---- shared helpers (cards, app page, bundle) ----------------------------------
    function fmtSize(b) {
        if (!b || b <= 0) return ""
        return b >= 1073741824 ? (b / 1073741824).toFixed(1) + " GB" : Math.max(1, Math.round(b / 1048576)) + " MB"
    }
    // where an app comes from, in plain words (app page) and short (tiles)
    function srcWords(s) {
        return s === "flathub" ? qsTr("Flathub에서 제공") : s === "repo" ? qsTr("DelayOS 저장소에서 제공")
            : s === "engine" ? qsTr("딜레이엔진으로 실행") : s === "web" ? qsTr("웹에서 실행 · 브라우저 필요") : s === "aur" ? qsTr("AUR에서 제공") : ""
    }
    function srcShort(s) {
        return s === "flathub" ? "Flathub" : s === "repo" ? qsTr("DelayOS 저장소") : s === "engine" ? qsTr("딜레이엔진")
            : s === "web" ? qsTr("웹") : s === "aur" ? "AUR" : ""
    }
    readonly property var catTones: ({ Browsers: "#2D8CD8", Chat: "#4D6BFE", Media: "#E0464E", Office: "#F07A2E", Creative: "#D9488B",
                                       Development: "#6B5BD6", Utilities: "#7A7F8A", Gaming: "#2FA66A", Education: "#E6A817", Hardware: "#16A3B8",
                                       "@games": "#1E9E9A", "@windows": "#9A5CD0", popular: "#4D6BFE" })
    readonly property var catIcons: ({ Browsers: "g:web", Chat: "dialog-messages", Media: "media-playback-start", Office: "document-edit",
                                       Creative: "insert-image", Development: "g:terminal", Utilities: "configure", Gaming: "g:gamepad",
                                       Education: "g:lang", Hardware: "computer", "@games": "g:gamepad", "@windows": "window-duplicate", popular: "starred-symbolic" })

    // ---- navigation ------------------------------------------------------------------
    function go(v) { if (v === view) return; history = history.concat([view]).slice(-30); view = v }
    function pick(v) { search.text = ""; history = []; view = v }          // the rail: a fresh start in that section
    function openApp(a) { appId = a.id; if (view !== "app") go("app") }
    function back() {
        if (!history.length) { view = "home"; return }
        var h = history.slice(), v = h.pop()
        history = h
        if (v === "search" && search.query.trim() === "") v = h.length ? h[h.length - 1] : "home"
        view = v
    }
    function handleArgs(a) {
        if (!a || !a.length) return
        if (a[0] !== "--search") search.text = ""       // a second launch can arrive while a search is shown
        if (a[0] === "--installed" || a[0] === "--updates") pick("installed")
        else if (a[0] === "--windows") pick("windows")
        else if (a[0] === "--games") { gameId = a.length > 1 ? a[1] : ""; pick("games") }
        else if (a[0] === "--mac") pick("macapps")
        else if (a[0] === "--linux") pick("linuxapps")
        else if (a[0] === "--search" && a.length > 1) search.text = a[1]
        else if (a[0] === "--linux-file" && a.length > 1) lxFileDlg.start(a[1].replace(/^file:\/\//, ""))
        else if (a[0].indexOf("-") !== 0) { appId = a[0].replace(/^appstream:\/*/, "").replace(/\.desktop$/, ""); go("app") }
    }
    readonly property var railMain: [
        { id: "home", label: qsTr("홈"), icon: "go-home" },
        { id: "browse", label: win.embedded ? qsTr("둘러보기") : qsTr("앱"), icon: "view-app-grid-symbolic" },
        { id: "games", label: qsTr("게임"), icon: "g:gamepad" },
        { id: "windows", label: qsTr("Windows 앱"), icon: "window-duplicate" },
        { id: "installed", label: qsTr("라이브러리"), icon: "view-list-details" }
    ].filter(function(r) { return !win.embedded || r.id !== "games" })
    readonly property var railMore: [
        { id: "macapps", label: qsTr("Mac 앱"), icon: "g:mac" },
        { id: "linuxapps", label: qsTr("리눅스 앱"), icon: "g:terminal" }
    ]

    // ---- shared store state --------------------------------------------------
    QtObject {
        id: store
        property var jobs: ({})            // id -> {frac, text}
        property var inst: ({ flatpak: [], repo: [] })
        property var override: ({})        // id -> bool after install/remove
        property var keySrc: ({})          // id -> app (for finished handling)
        property var removing: ({})        // id -> true while its job is a removal (the job text changes with progress)
        property var engDest: ({})         // Delay Engine app id -> the installer file being downloaded
        property int engBusy: 0            // Delay Engine downloads running
        function isInstalled(a) {
            if (!a || !a.id) return false
            if (a.source === "engine" || a.source === "web") return false
            if (override[a.id] !== undefined) return override[a.id]
            if (a.installed !== undefined) return a.installed
            return a.source === "flathub" ? inst.flatpak.indexOf((a.pkg || "").toLowerCase()) >= 0 : inst.repo.indexOf(a.pkg) >= 0
        }
        function setJob(k, v) { var j = Object.assign({}, jobs); if (v) j[k] = v; else delete j[k]; jobs = j }
        function install(a) {
            if (!a || !a.id) return
            if (a.source === "web") { if (a.url) sys.openUrl(a.url); return }
            if (a.source === "engine") { engineInstall(a); return }
            if (a.source === "aur") { sys.detach(["konsole", "--hold", "-e", "/usr/lib/delayos/delay-aur"].concat((a.pkgs || a.pkg).split(" "))); return }
            if (installer.busy(a.id)) return       // already queued or running: a second job for the key is dropped by the installer
            keySrc[a.id] = a
            delete removing[a.id]
            setJob(a.id, { frac: 0, text: qsTr("대기 중") })
            // pkgs: every package of the app (Korean language pack, docker-compose …); pkg is the main one
            installer.install(a.id, a.source, a.pkgs || a.pkg)
        }
        // Windows-only app: the vendor's own installer is downloaded to 다운로드 (curl, progress from its bar)
        // and opened with delay-open, which runs it in the Delay Engine
        function engineInstall(a) {
            if (jobs[a.id] !== undefined) return
            keySrc[a.id] = a
            setJob(a.id, { frac: 0, text: qsTr("내려받는 중") })
            engBusy++
            win.call("storeback.engine_plan", [a.id], function(r) {
                if (!r || !r.argv) {
                    store.setJob(a.id, null); store.engBusy--
                    toast.show(qsTr("설치 파일을 내려받지 못했습니다"), "g:cross"); win.quitIfIdle(); return
                }
                store.engDest[a.id] = r.dest
                sys.spawn("eng:" + a.id, r.argv)
            })
        }
        function remove(a) {
            if (installer.busy(a.id)) return       // removing while it installs would mark it "제거됨" when the install ends
            keySrc[a.id] = a
            removing[a.id] = true
            setJob(a.id, { frac: 0, text: qsTr("제거 중") })
            installer.remove(a.id, a.source, a.pkg)
        }
        function removeAny(a) {
            if (a.alt && a.alt.source === "flathub" && a.source !== "flathub" && inst.flatpak.indexOf((a.alt.pkg || "").toLowerCase()) >= 0 && inst.repo.indexOf(a.pkg) < 0)
                remove(Object.assign({}, a, { source: "flathub", pkg: a.alt.pkg }))
            else if (a.source === "flathub" && a.alt && inst.flatpak.indexOf((a.pkg || "").toLowerCase()) < 0) remove(Object.assign({}, a, { source: a.alt.source, pkg: a.alt.pkg }))
            else remove(a)
        }
        function launch(a) {
            if (a.source === "web") { if (a.url) sys.openUrl(a.url); return }
            win.call("storeback.launch_argv", [a.id, a.source, a.pkg], function(argv) { if (argv) sys.detach(argv) })
        }
        function refreshInstalled() { win.call("storeback.installed_ids", [], function(r) { if (r && r.flatpak) store.inst = r }) }
    }
    Connections {
        target: installer
        function onProgress(key, frac, text) { store.setJob(key, { frac: frac, text: store.removing[key] ? qsTr("제거 중") : text }) }
        function onFinished(key, ok, msg) {
            // not the job text: the installer's own "대기 중" replaced "제거 중" at once, so every removal
            // ended as "설치 완료" and the app stayed marked as installed
            var wasRemove = store.removing[key] === true
            delete store.removing[key]
            store.setJob(key, null)
            store.refreshInstalled()       // removeAny() picks Flathub or the repository package from this list
            if (key === "__edition__" || key === "__proton__" || key === "__linuxsupport__" || key === "com.valvesoftware.Steam") win.loadEdition()
            var why = msg ? ": " + msg.substr(0, 80) : ""
            if (key === "__edition__") { toast.show(ok ? qsTr("모두 설치했습니다. 이제 Full 구성입니다.") : qsTr("모두 설치하지 못했습니다") + why, ok ? "g:check" : "g:cross"); return }
            if (key === "__proton__") { toast.show(ok ? qsTr("Proton을 설치했습니다. Steam에서 Windows용 게임을 실행할 수 있습니다.") : qsTr("Proton을 설치하지 못했습니다") + why, ok ? "g:check" : "g:cross"); return }
            if (key === "__linuxsupport__") { if (!ok) toast.show(qsTr("Linux 앱 지원을 설치하지 못했습니다") + why, "g:cross"); return }
            if (key === "__update__") { toast.show(ok ? qsTr("앱을 모두 업데이트했습니다") : qsTr("업데이트하지 못했습니다"), ok ? "g:check" : "g:cross"); return }
            var a = store.keySrc[key]
            if (ok) {
                var o = Object.assign({}, store.override)
                o[key] = !wasRemove; store.override = o
                toast.show((o[key] ? qsTr("%1 설치 완료") : qsTr("%1 제거됨")).arg(a ? a.name : key), "g:check")
            } else toast.show(qsTr("작업을 완료하지 못했습니다") + (msg ? ": " + msg.substr(0, 60) : ""), "g:cross")
        }
    }
    Connections {
        target: sys
        function onAccentChanged(a) { if (a) Theme.accent = a }
        function onDarkChanged(d) { Theme.dark = d }
        // Delay Engine downloads (store.engineInstall): curl's bar ends in "45.2%"
        function onProcLine(id, l) {
            if (id.indexOf("eng:") !== 0) return
            var k = id.substr(4), m = l.match(/(\d{1,3}(?:\.\d)?)%/)
            if (m && store.jobs[k]) store.setJob(k, { frac: Math.min(1, parseFloat(m[1]) / 100), text: qsTr("내려받는 중") })
        }
        function onProcDone(id, code) {
            if (id.indexOf("eng:") !== 0) return
            var k = id.substr(4), a = store.keySrc[k], dest = store.engDest[k]
            store.setJob(k, null)
            store.engBusy = Math.max(0, store.engBusy - 1)
            if (code === 0 && dest) {
                sys.detach(["delay-open", dest])
                toast.show(qsTr("%1 설치 프로그램을 딜레이엔진에서 엽니다").arg(a ? a.name : k), "g:check")
            } else toast.show(qsTr("설치 파일을 내려받지 못했습니다"), "g:cross")
            win.quitIfIdle()
        }
    }
    Component.onCompleted: {
        var _ac = sys.accent(); if (_ac) Theme.accent = _ac; Theme.dark = sys.dark()
        store.refreshInstalled()
        checkNet()
        loadEdition()
        call("storeback.home", [], function(r) { if (r && r.categories) win.homeData = r })
        handleArgs(startArgs)
    }
    // Closing the window while something installs ended the Store and with it the job (pacman under pkexec
    // stopped halfway, a Flatpak pull cut off). The window asks now; 창 닫기 only hides it, the jobs run to
    // their end and the Store quits by itself after the last one. Opening the Store again shows the window.
    property bool closeWhenIdle: false
    property bool lxBusy: false          // 리눅스 앱 (LinuxPage.qml): a delay-linuxapp job runs under this Store
    property bool lxFileBusy: false      // a double-clicked .deb / .rpm installs (LinuxFileDialog.qml)
    function busyNow() { return installer.active || lxBusy || lxFileBusy || store.engBusy > 0 }
    function quitIfIdle() { if (closeWhenIdle && !busyNow()) Qt.quit() }
    // the window that shows this view asks before it closes while something installs (main.qml / Delay Hub)
    function askQuit() { quitDlg.open() }
    onLxBusyChanged: quitIfIdle()
    onLxFileBusyChanged: quitIfIdle()
    Connections { target: installer; function onQueueChanged() { win.quitIfIdle() } }

    // ---- title area -----------------------------------------------------------------
    Item {
        id: titleArea
        width: parent.width; height: 56
        Rectangle {
            id: backBtn
            x: 12; anchors.verticalCenter: parent.verticalCenter
            width: 36; height: 36; radius: Theme.rSm
            visible: win.canBack
            color: bma.pressed ? Theme.pressed : bma.containsMouse ? Theme.hover : "transparent"
            SIcon { anchors.centerIn: parent; name: "go-previous"; size: 16; tint: Theme.text1 }
            MouseArea { id: bma; anchors.fill: parent; hoverEnabled: true; onClicked: win.back()
                activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(backBtn, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, bma) }
        }
        // embedded (Delay Hub): the sections as pill tabs where the Store mark would be
        Row {
            id: tabsRow
            visible: win.embedded
            x: win.canBack ? 56 : 18; anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            Repeater {
                model: win.railMain.concat(win.railMore)
                Rectangle {
                    id: tb
                    readonly property bool sel: win.view === modelData.id
                    width: tbRow.implicitWidth + 24; height: 32; radius: 16
                    color: sel ? Theme.accent : tbma.pressed ? Theme.pressed : tbma.containsMouse ? Theme.hover : "transparent"
                    Behavior on color { ColorAnimation { duration: Theme.fastMs } }
                    Row { id: tbRow; anchors.centerIn: parent; spacing: 6
                        SIcon { name: modelData.icon; size: 13; tint: tb.sel ? Theme.textOnAccent : Theme.text2; anchors.verticalCenter: parent.verticalCenter }
                        SText { text: modelData.label; font.pixelSize: 12; font.weight: tb.sel ? Font.DemiBold : Font.Normal
                                color: tb.sel ? Theme.textOnAccent : Theme.text1; anchors.verticalCenter: parent.verticalCenter } }
                    MouseArea { id: tbma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: win.pick(modelData.id)
                        activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(tb, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, tbma) }
                }
            }
        }
        Row {
            id: mark
            visible: !win.embedded
            x: win.canBack ? 56 : 22; anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            // the Store mark: an arrow coming down onto a shelf, on an accent tile
            Rectangle {
                width: 26; height: 26; radius: 8
                gradient: Gradient { orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: Theme.accent } GradientStop { position: 1; color: Qt.darker(Theme.accent, 1.35) } }
                SIcon { anchors.centerIn: parent; anchors.verticalCenterOffset: -1; name: "download"; size: 14; tint: Theme.textOnAccent }
                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 5; width: 12; height: 1.5; radius: 1; color: Theme.textOnAccent; opacity: 0.8 }
            }
            SText { text: qsTr("딜레이스토어"); font.pixelSize: 13; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
        }
        SField {
            id: search
            // embedded: right of the tabs (and left of the activity pill), as wide as there is room for
            x: win.embedded ? Math.max(tabsRow.x + tabsRow.width + 16, parent.width - width - (activity.visible ? activity.width + 32 : 16))
                            : (parent.width - width) / 2
            anchors.verticalCenter: parent.verticalCenter
            width: win.embedded ? Math.max(180, Math.min(340, parent.width - tabsRow.x - tabsRow.width - 32 - (activity.visible ? activity.width + 16 : 0)))
                                : Math.max(220, Math.min(520, parent.width - 2 * (mark.x + mark.width + 36)))
            implicitHeight: 34
            radius: 17
            placeholder: qsTr("앱, 게임 검색")
            fontSize: 13
            onQueryChanged: searchTimer.restart()
            onEscaped: text = ""
            Timer {
                id: searchTimer; interval: 250
                onTriggered: {
                    var q = search.query.trim()
                    if (q.length) { win.query = q; if (win.view !== "search") win.go("search") }
                    else if (win.view === "search") win.back()
                }
            }
        }
        // something installs: a pill at the right end (it replaces the old banner over the pages)
        Rectangle {
            id: activity
            readonly property int n: Object.keys(store.jobs).filter(function(k) { return k.indexOf("__") !== 0 }).length + (store.jobs["__update__"] ? 1 : 0)
            visible: n > 0
            anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
            height: 30; radius: 15; width: actRow.implicitWidth + 24
            color: ama.containsMouse ? Theme.hoverStrong : Theme.hover
            border.width: 1; border.color: Theme.accentBorder
            Row {
                id: actRow; anchors.centerIn: parent; spacing: 8
                SSpinner { size: 14; anchors.verticalCenter: parent.verticalCenter }
                SText { text: qsTr("설치 %1개 진행 중").arg(activity.n); font.pixelSize: 12; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
            }
            MouseArea { id: ama; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: win.pick("installed") }
        }
    }

    // ---- navigation rail ---------------------------------------------------------------
    component RailItem: Item {
        id: ri
        required property var modelData
        property var item: ({})
        readonly property bool sel: win.view === ri.item.id
        width: 80; height: 62
        Rectangle { anchors.fill: parent; anchors.margins: 3; radius: Theme.rMd
            color: rma.pressed ? Theme.pressed : rma.containsMouse && !ri.sel ? Theme.hover : "transparent" }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter; y: 9
            width: 44; height: 28; radius: 14
            color: ri.sel ? Theme.accent : "transparent"
            Behavior on color { ColorAnimation { duration: Theme.fastMs } }
            SIcon { anchors.centerIn: parent; name: ri.item.icon; size: 16; tint: ri.sel ? Theme.textOnAccent : Theme.text2 }
        }
        SText {
            anchors.horizontalCenter: parent.horizontalCenter; y: 40; width: 76
            horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
            text: ri.item.label; font.pixelSize: 11
            color: ri.sel ? Theme.text1 : Theme.text2; font.weight: ri.sel ? Font.DemiBold : Font.Normal
        }
        MouseArea { id: rma; anchors.fill: parent; hoverEnabled: true; onClicked: win.pick(ri.item.id) }
        // keyboard: Tab / ↑ ↓ through the sections, Space / Enter open one
        activeFocusOnTab: true
        onActiveFocusChanged: Theme.focusRing(ri, activeFocus)
        Keys.onPressed: (e) => {
            if (Theme.isActivate(e)) win.pick(ri.item.id)
            else if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) Theme.focusStep(ri, e.key === Qt.Key_Down)
            else return
            e.accepted = true
        }
    }
    Column {
        id: rail
        visible: !win.embedded
        x: 4; y: 60; width: 80
        spacing: 2
        Repeater { model: win.railMain; RailItem { item: modelData } }
        Item { width: 80; height: 13; Rectangle { anchors.centerIn: parent; width: 36; height: 1; color: Theme.divider } }
        Repeater { model: win.railMore; RailItem { item: modelData } }
    }

    // ---- page layer (Mica look: near-opaque, only its top-left corner shows its rounding) --------------
    Rectangle {
        id: layer
        x: win.embedded ? 0 : 88; y: 56
        width: parent.width - x + radius; height: parent.height - y + radius
        radius: Theme.rLg
        color: Theme.dark ? Qt.rgba(1, 1, 1, 0.03) : Qt.rgba(1, 1, 1, 0.62)
        border.width: 1; border.color: Theme.rim
    }
    Rectangle {
        id: offlineStrip
        visible: win.offline
        x: layer.x + 24; y: layer.y + 14; width: win.width - x - 24; height: offTxt.implicitHeight + 16
        radius: Theme.rSm
        color: Qt.rgba(0.90, 0.66, 0.09, Theme.dark ? 0.16 : 0.14)
        SIcon { x: 12; anchors.verticalCenter: parent.verticalCenter; name: "network-offline"; size: 14; tint: Theme.text2 }
        SText { id: offTxt; x: 34; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 46; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap
                text: qsTr("인터넷에 연결되어 있지 않아요. 저장된 목록을 보여 드리고, 설치와 업데이트는 연결한 뒤에 할 수 있어요.") }
    }
    Item {
        id: content
        x: layer.x + 28
        y: offlineStrip.visible ? offlineStrip.y + offlineStrip.height + 14 : layer.y + 22
        width: win.width - x - 22
        height: win.height - y

        // Every page is built at its first visit and then only hidden. A page that is shown again starts as a
        // new one would (scrolled to the top, filters cleared) and asks for its data again; the answer only
        // replaces what is shown when it differs, so an unchanged list is not built again.
        KeptPage { view: "browse"; sourceComponent: browsePage }
        KeptPage { view: "windows"; sourceComponent: windowsPage }
        KeptPage { view: "installed"; sourceComponent: installedPage }
        KeptPage { view: "macapps"; sourceComponent: macPage }
        KeptPage { view: "linuxapps"; sourceComponent: linuxPage }
        KeptPage { view: "search"; sourceComponent: searchPage }
        KeptPage { view: "app"; sourceComponent: appPage }
        // 홈 and 게임 are the two heavy pages: built once, then kept
        Loader {
            id: homeL
            anchors.fill: parent
            active: false
            visible: win.view === "home"
            sourceComponent: homePage
            TPageIn { target: homeL }
            onVisibleChanged: if (visible) active = true
            Component.onCompleted: if (visible) active = true
        }
        Loader {
            id: gamesL
            anchors.fill: parent
            active: false
            visible: win.view === "games"
            sourceComponent: gamesPage
            TPageIn { target: gamesL }
            // the page asks for the catalog when it is created; a kept page asks again whenever it is shown
            onVisibleChanged: if (visible) { if (active) gstore.reload(); else active = true }
            Component.onCompleted: if (visible) active = true
        }
        SToast { id: toast; bottomMargin: 18 }
        SDialog {
            id: quitDlg
            parent: win.Window.window ? win.Window.window.contentItem : win
            title: qsTr("설치 중인 앱이 있습니다")
            text: qsTr("창을 닫아도 설치는 끝까지 진행되고, 모두 끝나면 Store가 저절로 종료됩니다.")
            acceptText: qsTr("창 닫기")
            rejectText: qsTr("계속 보기")
            cardWidth: 420
            onAccepted: { close(); win.closeWhenIdle = true; if (win.Window.window) win.Window.window.visible = false }
        }
        // a double-clicked .deb / .rpm (delay-store --linux-file FILE, from delay-open)
        LinuxFileDialog { id: lxFileDlg; parent: win.Window.window ? win.Window.window.contentItem : win }
        // 게임 catalog state shared by the 게임 page, the Windows 앱 page and the search results (storegames.py)
        GameStore { id: gstore }
    }

    // ---- page parts ----------------------------------------------------------------------------
    // tiles in as many columns of at least ~300 px as fit
    component TileGrid: Flow {
        id: tg
        property var apps: []
        property bool showDev: false
        readonly property int cols: Math.max(1, Math.floor((width + 12) / 312))
        readonly property int tileW: Math.floor((width - (cols - 1) * 12) / cols)
        spacing: 12
        // Not drawn while it is outside the scrolled view (plus a screen of margin): opacity 0 keeps the layout
        // (a hidden item would collapse the Column) and the renderer skips it.
        property Flickable fl: null
        Component.onCompleted: { var p = parent; while (p && p.contentY === undefined) p = p.parent; fl = p }
        readonly property bool inView: {
            if (!fl || !fl.contentItem) return true
            var top = tg.mapToItem(fl.contentItem, 0, 0).y
            return top + tg.height > fl.contentY - fl.height && top < fl.contentY + 2 * fl.height
        }
        // `fade`: what SAppear animates when the tiles arrive (opacity itself is bound to inView)
        property real fade: 1
        opacity: inView ? fade : 0
        Repeater { model: tg.apps; AppCard { app: modelData; showDev: tg.showDev; width: tg.tileW; onOpen: win.openApp(modelData) } }
    }
    // 앱 grows by 60 tiles while scrolling; the tiles sit in blocks of 60 (whole rows for 1 to 6 columns) and a
    // step only builds the new block
    component ChunkGrid: Column {
        id: chg
        property var apps: []
        property int shown: 60
        property bool showDev: false
        spacing: 12
        Repeater {
            model: Math.ceil(chg.apps.length / 60)
            TileGrid {
                readonly property bool on: index * 60 < chg.shown
                width: chg.width; showDev: chg.showDev
                visible: on
                apps: on ? chg.apps.slice(index * 60, index * 60 + 60) : []
            }
        }
    }
    component KeptPage: Loader {
        id: kp
        property string view
        anchors.fill: parent
        active: false
        visible: win.view === view
        onVisibleChanged: if (visible) { if (active) { if (item && item.reshow) item.reshow() } else active = true }
        TPageIn { target: kp }
        Component.onCompleted: if (visible) active = true
    }
    function same(a, b) { return JSON.stringify(a) === JSON.stringify(b) }
    component SectionHead: Item {
        id: sh
        property string title: ""
        property string sub: ""
        property bool more: false
        signal moreClicked()
        width: content.width; height: Math.max(36, shCol.implicitHeight)
        Column {
            id: shCol
            anchors.bottom: parent.bottom; width: parent.width - 120
            spacing: 2
            SText { text: sh.title; font.pixelSize: 18; font.weight: Font.DemiBold }
            SText { visible: sh.sub !== ""; width: parent.width; text: sh.sub; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone }
        }
        SButton { visible: sh.more; anchors.right: parent.right; anchors.bottom: parent.bottom; implicitHeight: 30; radius: 15; kind: "ghost"
                  icon: "go-next"; text: qsTr("모두 보기"); onClicked: sh.moreClicked() }
    }
    // category tiles of the home page (+ 게임 and Windows 앱)
    component CategoryTiles: Grid {
        id: ct
        readonly property var items: (win.homeData ? win.homeData.categories.filter(function(c) { return c.id !== "popular" }) : [])
                                     .concat((win.embedded ? [] : [{ id: "@games", label: qsTr("게임") }]).concat([{ id: "@windows", label: qsTr("Windows 앱") }]))
        columns: Math.max(2, Math.floor((width + 10) / 190))
        spacing: 10
        Repeater {
            model: ct.items
            Rectangle {
                id: tile
                readonly property color tone: win.catTones[modelData.id] || Theme.accent
                width: Math.floor((ct.width - (ct.columns - 1) * 10) / ct.columns); height: 64
                radius: Theme.rMd
                color: tma.pressed ? Theme.card2 : tma.containsMouse ? Theme.cardHover : Theme.card
                border.width: 1; border.color: Theme.rim
                Rectangle {
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    width: 40; height: 40; radius: Theme.rSm
                    color: Qt.rgba(tile.tone.r, tile.tone.g, tile.tone.b, Theme.dark ? 0.22 : 0.14)
                    SIcon { anchors.centerIn: parent; name: win.catIcons[modelData.id] || "tag"; size: 19; tint: Theme.dark ? Qt.lighter(tile.tone, 1.3) : Qt.darker(tile.tone, 1.15) }
                }
                SText { x: 64; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 74; text: modelData.label; font.pixelSize: 13; font.weight: Font.DemiBold; elide: Text.ElideRight }
                MouseArea {
                    id: tma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(tile, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, tma)
                    onClicked: {
                        if (modelData.id === "@games") win.go("games")
                        else if (modelData.id === "@windows") win.go("windows")
                        else { win.category = modelData.id; win.go("browse") }
                    }
                }
            }
        }
    }
    component Scroller: Flickable {
        default property alias body: col.data
        property alias column: col
        contentHeight: col.implicitHeight + 60
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        C.ScrollBar.vertical: C.ScrollBar { contentItem: Rectangle { implicitWidth: 4; radius: 2; color: Qt.rgba(0.5,0.5,0.5,0.4) } }
        Column { id: col; width: content.width; spacing: 16 }
    }

    // ---- pages -------------------------------------------------------------------
    Component {
        id: homePage
        Scroller {
            id: hp
            // the catalog answer arrives after the page is shown (spinner first): the tiles that come with it
            // fade up from 35 % instead of popping in. Not when the page is built with the answer already there.
            property bool armed: false
            Component.onCompleted: Qt.callLater(function() { hp.armed = true })
            Connections { target: win; function onHomeDataChanged() { if (hp.armed && win.homeData) popIn.play() } }
            SAppear { id: popIn; target: popGrid; prop: "fade" }
            Hero { width: content.width; icons: win.homeData && win.homeData.icons ? win.homeData.icons : ({}) }
            LiteBanner { width: content.width }
            RecommendedRow { width: content.width }
            SectionHead { title: qsTr("카테고리") }
            CategoryTiles { width: content.width }
            SectionHead {
                title: qsTr("전 세계에서 많이 쓰는 앱"); sub: qsTr("Flathub, DelayOS 저장소, 제작사 공식 설치 파일에서 클릭 한 번으로")
                more: true; onMoreClicked: { win.category = "popular"; win.go("browse") }
            }
            SSpinner { visible: !win.homeData; size: 28; anchors.horizontalCenter: parent.horizontalCenter }
            TileGrid { id: popGrid; width: content.width; apps: win.homeData && win.homeData.popular ? win.homeData.popular : [] }
            Repeater {
                model: win.homeData ? win.homeData.rows : []
                Column {
                    id: catRow
                    width: content.width; spacing: 12
                    SAppear { id: rowIn; target: catRow }
                    Component.onCompleted: if (hp.armed) rowIn.play()
                    SectionHead { title: modelData.label; more: true; onMoreClicked: { win.category = modelData.id; win.go("browse") } }
                    TileGrid { width: parent.width; apps: modelData.apps }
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
            property int shown: 60
            property string loaded: ""
            function load() {
                loading = true; shown = 60
                var c = win.category
                win.call("storeback.category", [c], function(r) {
                    if (c !== win.category) return      // an older answer: the newer call fills the page
                    bp.loading = false; bp.loaded = c; if (r && r.apps && !win.same(r.apps, bp.apps)) { bp.apps = r.apps; gridIn.play() } })
            }
            // a category's tiles (first answer, another tab) fade up in place; the quiet refresh in reshow() does not move
            SAppear { id: gridIn; target: bpGrid }
            function reshow() {
                contentY = 0; shown = 60
                if (loading) return
                var c = win.category
                if (c !== loaded) { load(); return }
                win.call("storeback.category", [c], function(r) { if (c === win.category && r && r.apps && !win.same(r.apps, bp.apps)) bp.apps = r.apps })
            }
            Component.onCompleted: load()
            // hidden: the page is shown next with the new category, as a new page would be (spinner, no old tiles)
            Connections { target: win; function onCategoryChanged() { if (!bp.visible) bp.apps = []; bp.load() } }
            onContentYChanged: if (contentY + height > contentHeight - 400 && shown < apps.length) shown += 60
            SText { text: qsTr("앱"); font.pixelSize: 28; font.weight: Font.DemiBold }
            TabStrip { width: content.width; model: win.homeData ? win.homeData.categories : []; current: win.category; onPicked: (id) => win.category = id }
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
            // results replaced in place while typing: the new tiles fade up from 35 % (swapMs)
            SAppear { id: resIn; target: resGrid; prop: "fade" }
            function reshow() { contentY = 0 }
            Component.onCompleted: load()
            // hidden: shown next with the new query, as a new page would be (no old results meanwhile)
            Connections { target: win; function onQueryChanged() { if (!sp.visible) { sp.res = []; gres.res = [] } sp.load() } }
            SText { text: qsTr("“%1” 검색 결과").arg(win.query); font.pixelSize: 22; font.weight: Font.DemiBold }
            // games first: 발로란트, 배그, 롤 ... are not in AppStream (storegames.search)
            GameResults { id: gres; width: content.width; query: win.query }
            SText { visible: gres.count > 0 && sp.res.length > 0; text: qsTr("앱"); font.pixelSize: 18; font.weight: Font.DemiBold }
            SText { visible: sp.loading; text: qsTr("불러오는 중…"); role: "sub"; font.pixelSize: 13 }
            SText { visible: !sp.loading && sp.res.length === 0 && gres.count === 0; text: qsTr("찾는 앱이 없습니다. 다른 이름으로 검색해 보세요."); role: "sub"; font.pixelSize: 13 }
            TileGrid { id: resGrid; width: content.width; showDev: true; apps: sp.res }
        }
    }
    // "Windows 앱": Windows-only apps of the catalogue (the vendor's installer runs in the Delay Engine) and the
    // games that can only be tried there
    Component {
        id: windowsPage
        Scroller {
            id: wp
            property var apps: []
            readonly property var winGames: gstore.cat ? gstore.cat.games.filter(function(g) { return g.platform === "windows" }) : []
            readonly property int gcols: Math.max(2, Math.floor((content.width + 12) / 232))
            function load() {
                win.call("storeback.category", ["Windows"], function(r) { if (r && r.apps && !win.same(r.apps, wp.apps)) wp.apps = r.apps })
                gstore.ensure()
            }
            function reshow() { contentY = 0; load() }
            Component.onCompleted: load()
            SText { text: qsTr("Windows 앱"); font.pixelSize: 28; font.weight: Font.DemiBold }
            Rectangle {
                width: content.width; height: engRow.implicitHeight + 36
                radius: Theme.rLg; color: Theme.card; border.width: 1; border.color: Theme.rim
                RowLayout {
                    id: engRow
                    x: 20; y: 18; width: parent.width - 40
                    spacing: 16
                    Rectangle {
                        Layout.alignment: Qt.AlignTop
                        width: 44; height: 44; radius: Theme.rSm
                        color: Qt.rgba(0.60, 0.36, 0.82, Theme.dark ? 0.24 : 0.14)
                        SIcon { anchors.centerIn: parent; name: "window-duplicate"; size: 22; tint: Theme.dark ? "#C9A6EC" : "#7A3FB0" }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        SText { text: qsTr("딜레이엔진"); font.pixelSize: 15; font.weight: Font.DemiBold }
                        SText { Layout.fillWidth: true; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone; lineHeight: 1.25
                            text: qsTr("Windows 전용 앱은 딜레이엔진에서 실행됩니다. Store는 제작사 공식 사이트의 설치 파일만 내려받아 엽니다. 내려받은 .exe 파일을 두 번 클릭해도 딜레이엔진에서 열립니다. 모든 프로그램이 동작하는 것은 아닙니다.") }
                    }
                    SButton { Layout.alignment: Qt.AlignVCenter; implicitHeight: 34; radius: 17; icon: "configure"; text: qsTr("딜레이엔진 설정")
                              onClicked: sys.detach(["delay-settings", "appsupport#windows"]) }
                }
            }
            SectionHead { title: qsTr("Windows용 앱"); visible: wp.apps.length > 0 }
            TileGrid { width: content.width; apps: wp.apps }
            SectionHead { title: qsTr("딜레이엔진으로 시도하는 게임"); sub: qsTr("Windows용 설치 파일만 있는 게임입니다. 실행을 보장하지 않습니다."); visible: wp.winGames.length > 0 }
            Flow {
                width: content.width; spacing: 12
                Repeater { model: wp.winGames; GameCard { game: modelData; width: Math.floor((content.width - (wp.gcols - 1) * 12) / wp.gcols); onOpen: gstore.open(modelData) } }
            }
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
            // hidden: reshow() loads the list when the page is shown again (the update check is a network
            // query, not something to run after every install while another page is up)
            Connections { target: installer; function onFinished() { if (ip.visible) ip.load() } }
            Item { width: content.width; height: 44
                SText { text: qsTr("라이브러리"); font.pixelSize: 28; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
                SButton { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; implicitHeight: 34; radius: 17
                    visible: ip.upd.length > 0; kind: "accent"; icon: "view-refresh"; text: qsTr("모두 업데이트 (") + ip.upd.length + ")"
                    busy: store.jobs["__update__"] !== undefined; onClicked: { store.setJob("__update__", { frac: 0, text: "" }); installer.updateAll() } }
            }
            // update state as a quiet line with an icon
            Row {
                spacing: 8
                SIcon { name: ip.upd.length ? "view-refresh" : ip.updState === "failed" ? "network-offline" : "g:check"; size: 14
                        tint: ip.upd.length ? Theme.accentText : ip.updState === "ok" ? Theme.success : Theme.text3; anchors.verticalCenter: parent.verticalCenter }
                SText { text: ip.loading ? qsTr("불러오는 중…") : ip.upd.length ? qsTr("업데이트 %1개를 사용할 수 있습니다").arg(ip.upd.length) : ip.updState === "checking" ? qsTr("업데이트를 확인하는 중…") : ip.updState === "failed" ? qsTr("업데이트를 확인하지 못했습니다. 인터넷 연결을 확인하세요.") : qsTr("모든 앱이 최신 상태입니다"); role: "sub"; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter }
            }
            SText { visible: !ip.loading; text: qsTr("설치된 앱 %1개").arg(ip.apps.length); font.pixelSize: 18; font.weight: Font.DemiBold; topPadding: 6 }
            // one panel with a row per app (fades up as one when the list arrives, swapMs)
            SAppear { id: listIn; target: instPanel }
            Rectangle {
                id: instPanel
                visible: ip.apps.length > 0
                width: content.width; height: instList.implicitHeight
                radius: Theme.rMd; color: Theme.card; border.width: 1; border.color: Theme.rim
                Column {
                    id: instList
                    width: parent.width
                    Repeater {
                        model: ip.apps
                        Item {
                            id: row
                            width: instList.width; height: 62
                            readonly property var job: store.jobs[modelData.id]
                            Rectangle { anchors.fill: parent; anchors.margins: 4; radius: Theme.rSm; color: rma.containsMouse ? Theme.hover : "transparent" }
                            Rectangle { visible: index > 0; x: 16; width: parent.width - 32; height: 1; color: Theme.divider }
                            MouseArea { id: rma; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(row, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, rma); anchors.fill: parent; hoverEnabled: true; onClicked: win.openApp(modelData) }
                            SAppIcon { x: 18; anchors.verticalCenter: parent.verticalCenter; size: 34; source: modelData.icon || ""; fallback: "application-x-executable" }
                            Column { x: 66; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 66 - 330
                                SText { text: modelData.name; font.weight: Font.DemiBold; width: parent.width; elide: Text.ElideRight }
                                SText { text: win.srcShort(modelData.source) + (modelData.dev ? " · " + modelData.dev : ""); role: "sub"; font.pixelSize: 12; width: parent.width; elide: Text.ElideRight } }
                            Row { anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter; spacing: 8
                                SText { visible: !!row.job; text: row.job ? row.job.text : ""; role: "sub"; width: 150; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter }
                                SButton { implicitHeight: 30; radius: 15; icon: "window-new"; text: qsTr("열기"); onClicked: store.launch(modelData) }
                                SButton { implicitHeight: 30; radius: 15; icon: "edit-delete"; text: qsTr("제거"); visible: modelData.removable !== false; enabled: !row.job; onClicked: store.remove(modelData) } }
                        }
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
    // "리눅스 앱": apps of Debian / Ubuntu / Fedora (linuxapps.py; the UI says "Linux 앱 지원", never container). Built at the first visit only.
    Component {
        id: linuxPage
        LinuxPage { width: content.width }
    }
    // "게임": the game catalog with an honest badge per game (DelayOS에서 바로 / 딜레이엔진으로 시도 / 지원 안 됨)
    Component {
        id: gamesPage
        GamesPage { width: content.width }
    }
    Component {
        id: appPage
        AppPage { width: content.width; appId: win.appId }
    }
}
