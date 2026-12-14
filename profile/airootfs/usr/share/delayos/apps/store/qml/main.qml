// 하는 일: 딜레이스토어의 큰 창이에요. 왼쪽 메뉴, 검색창, 각 화면(홈·앱·게임·라이브러리…)과 설치 상태를 맡아요.
// 부르는 곳: /usr/bin/delay-store (syskit.run_app 이 이 파일을 열어요)
import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import QtQuick.Controls.Basic as C
import DelayUI
import DelaySys

// 딜레이스토어 (Delay Store), DelayOS's own layout:
//  - a rounded sidebar on the left: the DelayOS mark, the sections as pills (the chosen one is an accent
//    gradient with Delay Light around it): 홈, 앱, 게임, Windows 앱 (딜레이엔진), 라이브러리, then Mac 앱 and
//    리눅스 앱; a note at its foot
//  - over the pages: back (when there is somewhere to go back to), the search field across the whole width,
//    and an activity pill while something installs (it opens 라이브러리)
//  - solid surfaces everywhere (no glass): DelayOS's own Delay Light (SLight) marks edges and what is lit
Window {
    id: win
    width: Math.min(1200, Screen.desktopAvailableWidth - 40)
    height: Math.min(820, Screen.desktopAvailableHeight - 40)
    minimumWidth: 1080; minimumHeight: 560
    visible: true
    title: qsTr("딜레이스토어")
    color: Theme.windowBg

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
    onActiveChanged: if (active) { checkNet(); loadEdition() }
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
    // "repo" = pacman: DelayOS's own packages (delayos-*, linux-delayos, proton-delayos ...) or Arch Linux's
    function srcRepoOwn(pkg) { return /delayos/.test(pkg || "") }
    function srcWords(s, pkg) {
        return s === "flathub" ? qsTr("Flathub에서 제공") : s === "repo" ? (srcRepoOwn(pkg) ? qsTr("DelayOS 저장소에서 제공") : qsTr("Arch Linux 저장소에서 제공"))
            : s === "engine" ? qsTr("딜레이엔진으로 실행") : s === "web" ? qsTr("웹에서 실행 · 브라우저 필요") : s === "aur" ? qsTr("AUR에서 제공") : ""
    }
    function srcShort(s, pkg) {
        return s === "flathub" ? "Flathub" : s === "repo" ? (srcRepoOwn(pkg) ? qsTr("DelayOS 저장소") : qsTr("Arch Linux 저장소")) : s === "engine" ? qsTr("딜레이엔진")
            : s === "web" ? qsTr("웹") : s === "aur" ? "AUR" : ""
    }
    readonly property var catTones: ({ Browsers: "#2D8CD8", Chat: "#4D6BFE", Media: "#E0464E", Office: "#F07A2E", Creative: "#D9488B",
                                       Development: "#6B5BD6", Utilities: "#7A7F8A", Gaming: "#2FA66A", Education: "#E6A817", Hardware: "#16A3B8",
                                       "@games": "#1E9E9A", "@windows": "#9A5CD0", popular: "#4D6BFE" })
    readonly property var catIcons: ({ Browsers: "g:web", Chat: "g:chat", Media: "media-playback-start", Office: "document-edit",
                                       Creative: "insert-image", Development: "g:terminal", Utilities: "configure", Gaming: "g:gamepad",
                                       Education: "g:lang", Hardware: "computer", "@games": "g:gamepad", "@windows": "window-duplicate", popular: "starred-symbolic" })

    // ---- navigation ------------------------------------------------------------------
    function go(v) { if (v === view) return; history = history.concat([view]).slice(-30); view = v }
    function pick(v) { search.text = ""; history = []; view = v }          // the sidebar: a fresh start in that section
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
    // Every section says in one line what it is for (feedback: "many 'apps' places, which is for which?").
    // Android apps live in their own app ("Android 앱", delay-android-apps: it also installs Android support when it is
    // missing); its entry opens that app instead of a page.
    readonly property var railMain: [
        { id: "home", label: qsTr("홈"), hint: qsTr("추천 앱과 게임"), icon: "go-home" },
        { id: "browse", label: qsTr("DelayOS 앱"), hint: qsTr("이 PC에서 바로 실행"), icon: "view-app-grid-symbolic" },
        { id: "games", label: qsTr("게임"), hint: qsTr("PC 게임과 실행 방식"), icon: "g:gamepad" },
        { id: "windows", label: qsTr("Windows 앱"), hint: qsTr(".exe 앱, 딜레이엔진으로 실행"), icon: "window-duplicate" },
        { id: "installed", label: qsTr("라이브러리"), hint: qsTr("설치한 앱과 업데이트"), icon: "view-list-details" }
    ]
    readonly property var railMore: [
        { id: "macapps", label: qsTr("Mac 앱"), hint: qsTr("Mac 앱 대신 쓸 앱 찾기"), icon: "g:mac" },
        { id: "linuxapps", label: qsTr("리눅스 앱"), hint: qsTr("Ubuntu, Fedora용 (.deb, .rpm)"), icon: "g:terminal" },
        { id: "android", label: qsTr("Android 앱"), hint: qsTr("별도 앱에서 열림"), icon: "smartphone", run: ["delay-android-apps"] }
    ]
    function navTo(it) { if (it.run) sys.detach(it.run); else pick(it.id) }
    // the sections of the kinds of apps chosen in "앱 지원" (delay-welcome, [AppChoice] in delayosrc; a key not
    // written yet counts as chosen). Read when the Store starts.
    readonly property var chosen: ({ windows: sys.kread("delayosrc", "AppChoice", "Windows") !== "false",
                                     android: sys.kread("delayosrc", "AppChoice", "Android") !== "false",
                                     linuxapps: sys.kread("delayosrc", "AppChoice", "Linux") !== "false",
                                     macapps: sys.kread("delayosrc", "AppChoice", "Mac") !== "false" })
    function shown(list) { return list.filter(function(it) { return win.chosen[it.id] !== false }) }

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
        // 어려운 부분: jobs 를 통째로 새로 넣어야 화면이 바뀐 걸 알아요 (안의 값만 고치면 화면이 몰라요).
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
            // an app support installed from here after 앱 지원 left it out is chosen again (its section, Start entries)
            if (ok && !wasRemove) {
                var ks = (key + " " + ((store.keySrc[key] || {}).pkg || "")).toLowerCase()
                var kind = key === "__linuxsupport__" || ks.indexOf("distrobox") >= 0 ? "Linux"
                         : ks.indexOf("waydroid") >= 0 ? "Android" : /\bwine(-staging)?\b/.test(ks) ? "Windows" : ""
                if (kind) win.call("pkgs.support_add", [kind], function() {})
            }
            if (key === "__edition__") { toast.show(ok ? qsTr("모두 설치했습니다. 이제 Full 구성입니다.") : qsTr("모두 설치하지 못했습니다") + why, ok ? "g:check" : "g:cross"); return }
            // exit 4 of proton-install: system updates are pending and nothing was installed (no partial upgrade):
            // the Library page, where the user can update (their choice), as delay-store --updates opens it
            if (key === "__proton__" && !ok && installer.protonUpdateFirst) { toast.show(qsTr("먼저 시스템 업데이트가 필요합니다"), "g:cross"); win.pick("installed"); return }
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
        function onActivated(a) { win.closeWhenIdle = false; win.visible = true; win.handleArgs(a); win.raise(); win.requestActivate(); sys.raiseWindow() }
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
        handleArgs(appArgs)
    }
    // Closing the window while something installs ended the Store and with it the job (pacman under pkexec
    // stopped halfway, a Flatpak pull cut off). The window asks now; 창 닫기 only hides it, the jobs run to
    // their end and the Store quits by itself after the last one. Opening the Store again shows the window.
    property bool closeWhenIdle: false
    property bool lxBusy: false          // 리눅스 앱 (LinuxPage.qml): a delay-linuxapp job runs under this Store
    property bool lxFileBusy: false      // a double-clicked .deb / .rpm installs (LinuxFileDialog.qml)
    function busyNow() { return installer.active || lxBusy || lxFileBusy || store.engBusy > 0 }
    function quitIfIdle() { if (closeWhenIdle && !busyNow()) Qt.quit() }
    onClosing: (close) => {
        if (!busyNow()) return
        close.accepted = false
        quitDlg.open()
    }
    onLxBusyChanged: quitIfIdle()
    onLxFileBusyChanged: quitIfIdle()
    Connections { target: installer; function onQueueChanged() { win.quitIfIdle() } }

    // ---- sidebar (232): the DelayOS mark, the sections as pills, a note at the foot -------------------
    // One solid rounded panel (no glass): Delay Light gives it its top light edge.
    component NavPill: Item {
        id: ri
        required property var modelData
        property var item: ({})
        readonly property bool sel: win.view === ri.item.id
        width: 196; height: ri.item.hint ? 50 : 42
        Rectangle {
            id: pillBg
            anchors.fill: parent; radius: height / 2
            color: ri.sel ? "transparent" : rma.pressed ? Theme.pressed : rma.containsMouse ? Theme.hover : "transparent"
            gradient: ri.sel ? selGrad : null
            Gradient { id: selGrad; orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Qt.darker(Theme.accent, 1.45) } GradientStop { position: 1; color: Theme.accent } }
            SLight { radius: pillBg.radius; lit: ri.sel; edge: false; strength: 0.7 }
        }
        Row {
            x: 16; anchors.verticalCenter: parent.verticalCenter; spacing: 12
            SIcon { name: ri.item.icon; size: 16; tint: ri.sel ? "white" : Theme.text2; anchors.verticalCenter: parent.verticalCenter }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                SText { text: ri.item.label; font.pixelSize: 13; color: ri.sel ? "white" : Theme.text1
                        font.weight: ri.sel ? Font.DemiBold : Font.Normal }
                SText { visible: !!ri.item.hint; text: ri.item.hint || ""; width: 150; elide: Text.ElideRight; font.pixelSize: 11
                        color: ri.sel ? Qt.rgba(1, 1, 1, 0.8) : Theme.text3 }
            }
        }
        MouseArea { id: rma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: win.navTo(ri.item) }
        // keyboard: Tab / ↑ ↓ through the sections, Space / Enter open one
        activeFocusOnTab: true
        onActiveFocusChanged: Theme.focusRing(ri, activeFocus)
        Keys.onPressed: (e) => {
            if (Theme.isActivate(e)) win.navTo(ri.item)
            else if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) Theme.focusStep(ri, e.key === Qt.Key_Down)
            else return
            e.accepted = true
        }
    }
    Rectangle {
        id: side
        x: 10; y: 10; width: 216; height: parent.height - 20
        radius: Theme.rXl
        color: Theme.sidebar
        border.width: 1; border.color: Theme.rim
        SLight { radius: side.radius }
        // the mark: the DelayOS logo on a round accent tile, then the name
        Row {
            x: 16; y: 18; spacing: 11
            Rectangle {
                id: logoTile
                width: 40; height: 40; radius: 20
                gradient: Gradient {
                    GradientStop { position: 0; color: Qt.lighter(Theme.accent, 1.15) } GradientStop { position: 1; color: Qt.darker(Theme.accent, 1.5) } }
                SLight { radius: logoTile.radius; lit: true; edge: false; strength: 0.55 }
                SIcon { anchors.centerIn: parent; name: "delayos-logo-symbolic"; size: 24; tint: "white" }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                SText { text: "DelayOS"; font.pixelSize: 15; font.weight: Font.DemiBold }
                SText { text: qsTr("스토어"); role: "sub"; font.pixelSize: 12 }
            }
        }
        Column {
            id: navCol
            x: 10; y: 78; spacing: 4
            Repeater { model: win.shown(win.railMain); NavPill { item: modelData } }
            SText { visible: win.shown(win.railMore).length > 0; x: 16; topPadding: 14; bottomPadding: 6; text: qsTr("다른 운영 체제의 앱"); color: Theme.text3; font.pixelSize: 11; font.weight: Font.DemiBold }
            Repeater { model: win.shown(win.railMore); NavPill { item: modelData } }
        }
        Rectangle {
            x: 10; width: parent.width - 20
            anchors.bottom: parent.bottom; anchors.bottomMargin: 10
            height: footTxt.implicitHeight + 26; radius: Theme.rLg; color: Theme.card
            // a short window: the sections first, this note only when it fits under them
            visible: y >= navCol.y + navCol.height + 10
            border.width: 1; border.color: Theme.rim
            SText { id: footTxt; x: 14; y: 13; width: parent.width - 28; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; lineHeight: 1.2
                    text: qsTr("Flathub, DelayOS 저장소, 제작사 공식 설치 파일에서 가져오는 앱입니다.") }
        }
    }

    // ---- top bar: back, the search (the whole width), the activity pill ---------------------------------
    Item {
        id: titleArea
        x: side.x + side.width + 14; y: 14
        width: win.width - x - 18; height: 40
        Rectangle {
            id: backBtn
            anchors.verticalCenter: parent.verticalCenter
            width: win.canBack ? 40 : 0; height: 40; radius: 20
            visible: win.canBack
            color: bma.pressed ? Theme.pressed : bma.containsMouse ? Theme.cardHover : Theme.card
            border.width: 1; border.color: Theme.rim
            SIcon { anchors.centerIn: parent; name: "go-previous"; size: 16; tint: Theme.text1 }
            MouseArea { id: bma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: win.back()
                activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(backBtn, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, bma) }
        }
        SField {
            id: search
            x: win.canBack ? 50 : 0; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - (activity.visible ? activity.width + 10 : 0)
            implicitHeight: 40
            radius: 20
            placeholder: qsTr("앱, 게임 검색")
            fontSize: 13
            onQueryChanged: searchTimer.restart()
            onEscaped: text = ""
            // 글자를 칠 때마다 검색하지 않아요. 0.25초 동안 조용하면 그때 한 번 검색해요.
            Timer {
                id: searchTimer; interval: 250
                onTriggered: {
                    var q = search.query.trim()
                    if (q.length) { win.query = q; if (win.view !== "search") win.go("search") }
                    else if (win.view === "search") win.back()
                }
            }
        }
        // something installs: a pill at the right end (it opens 라이브러리)
        Rectangle {
            id: activity
            readonly property int n: Object.keys(store.jobs).filter(function(k) { return k.indexOf("__") !== 0 }).length + (store.jobs["__update__"] ? 1 : 0)
            visible: n > 0
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            height: 40; radius: 20; width: actRow.implicitWidth + 30
            color: ama.containsMouse ? Theme.cardHover : Theme.card
            border.width: 1; border.color: Theme.accentBorder
            SLight { radius: activity.radius; lit: true; edge: false; strength: 0.6 }
            Row {
                id: actRow; anchors.centerIn: parent; spacing: 8
                SSpinner { size: 14; anchors.verticalCenter: parent.verticalCenter }
                // removals are not counted as installs; only removals running: "제거 중"
                readonly property int ins: activity.n - Object.keys(store.jobs).filter(function(k) { return store.removing[k] === true }).length
                SText { text: actRow.ins > 0 ? qsTr("설치 %1개 진행 중").arg(actRow.ins) : qsTr("제거 중"); font.pixelSize: 12; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
            }
            MouseArea { id: ama; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: win.pick("installed") }
        }
    }

    Rectangle {
        id: offlineStrip
        visible: win.offline
        x: titleArea.x; y: titleArea.y + titleArea.height + 12; width: titleArea.width; height: offTxt.implicitHeight + 18
        radius: height / 2
        color: Qt.rgba(0.90, 0.66, 0.09, Theme.dark ? 0.16 : 0.14)
        SIcon { x: 16; anchors.verticalCenter: parent.verticalCenter; name: "network-offline"; size: 14; tint: Theme.text2 }
        SText { id: offTxt; x: 40; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 56; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap
                text: qsTr("인터넷에 연결되어 있지 않아요. 저장된 목록을 보여 드리고, 설치와 업데이트는 연결한 뒤에 할 수 있어요.") }
    }
    Item {
        id: content
        x: titleArea.x
        y: offlineStrip.visible ? offlineStrip.y + offlineStrip.height + 14 : titleArea.y + titleArea.height + 16
        width: titleArea.width
        height: win.height - y

        // Every page is built at its first visit and then only hidden. A page that is shown again starts as a
        // new one would (scrolled to the top, filters cleared) and asks for its data again; the answer only
        // replaces what is shown when it differs, so an unchanged list is not built again.
        // 주의(성능): 이걸 바꾸면 느려져요 — 화면은 처음 들어갈 때만 만들고, 그 뒤로는 숨기기만 해요
        KeptPage { view: "browse"; sourceComponent: browsePage }
        KeptPage { id: windowsL; view: "windows"; sourceComponent: windowsPage }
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
        // 게임 and Windows 앱 are the pages that cost most to build (~50 and ~40 ms of cards): once the Store
        // has been idle for a moment they are built in the background, a piece per frame (asynchronous
        // Loader), so the first visit shows them in the next frame instead of a frame late
        // 주의(성능): 이걸 바꾸면 느려져요 — 무거운 두 화면을 쉬는 틈에 미리 만들어 둬서 첫 방문이 빨라요
        Timer {
            interval: 1500; running: !Theme.lite          // (not on the light tier: it saves the memory instead)
            onTriggered: {
                if (!gamesL.active) { gamesL.asynchronous = true; gamesL.active = true }
                if (!windowsL.active) { windowsL.asynchronous = true; windowsL.active = true }
            }
        }
        SToast { id: toast; bottomMargin: 18 }
        SDialog {
            id: quitDlg
            parent: win.contentItem
            title: qsTr("설치 중인 앱이 있습니다")
            text: qsTr("창을 닫아도 설치는 끝까지 진행되고, 모두 끝나면 딜레이스토어가 저절로 종료됩니다.")
            acceptText: qsTr("창 닫기")
            rejectText: qsTr("계속 보기")
            cardWidth: 420
            onAccepted: { close(); win.closeWhenIdle = true; win.visible = false }
        }
        // a double-clicked .deb / .rpm (delay-store --linux-file FILE, from delay-open)
        LinuxFileDialog { id: lxFileDlg; parent: win.contentItem }
        // 게임 catalog state shared by the 게임 page, the Windows 앱 page and the search results (storegames.py)
        GameStore { id: gstore }
    }

    // ---- page parts ----------------------------------------------------------------------------
    // cards in as many columns of at least ~210 px as fit
    component TileGrid: Flow {
        id: tg
        property var apps: []
        property bool showDev: false
        readonly property int cols: Math.max(1, Math.floor((width + 12) / 222))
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
        // 주의(성능): 이걸 바꾸면 스크롤이 멈칫해요 — gradual 이면 카드를 한 번에 2장씩, 프레임 사이사이에 만들어요.
        // `gradual` (the blocks of 앱 after the first, which are built below the view while scrolling): the cards are
        // made two at a time between frames instead of all 60 in one go, which held the GUI thread for 55 to
        // 85 ms in the middle of a scroll (docs/en/latency.md, Round 19). Without it all cards are made at once,
        // as before. `made` counts the cards that exist; the Repeater only ever gets rows appended.
        property bool gradual: false
        property int made: 0
        onAppsChanged: { made = 0; cards.clear(); grow() }
        function grow() {
            var n = gradual ? Math.min(apps.length, made + 2) : apps.length
            for (var i = made; i < n; i++) cards.append({ at: i })
            made = n
            if (made < apps.length) growSoon.start()
        }
        Timer { id: growSoon; interval: 1; onTriggered: tg.grow() }
        ListModel { id: cards }
        Repeater { model: cards; AppCard { readonly property var item: tg.apps[at] || ({}); app: item; showDev: tg.showDev; width: tg.tileW; onOpen: win.openApp(item) } }
    }
    // 앱 grows by 60 tiles while scrolling; the tiles sit in blocks of 60 (whole rows for 1 to 6 columns) and a
    // step only builds the new block
    // 주의(성능): 이걸 바꾸면 느려져요 — 타일을 60개씩만 만들어요. 한꺼번에 다 만들면 화면이 멈칫해요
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
                gradual: index > 0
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
    // 주의(성능): 이걸 바꾸면 느려져요 — 답이 전과 같으면 목록을 다시 만들지 않으려고 여기서 비교해요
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
    // the home page's categories as pill chips, each with its glyph in its own tone (+ 게임 and Windows 앱)
    component CategoryTiles: TabStrip {
        model: (win.homeData ? win.homeData.categories.filter(function(c) { return c.id !== "popular" }) : [])
               .concat([{ id: "@games", label: qsTr("게임") }]).concat(win.chosen.windows ? [{ id: "@windows", label: qsTr("Windows 앱") }] : [])
               .map(function(c) { return { id: c.id, label: c.label, icon: win.catIcons[c.id] || "tag", tone: win.catTones[c.id] || "" } })
        onPicked: (id) => {
            if (id === "@games") win.go("games")
            else if (id === "@windows") win.go("windows")
            else { win.category = id; win.go("browse") }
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
            Hero { width: content.width; windows: win.chosen.windows; icons: win.homeData && win.homeData.icons ? win.homeData.icons : ({}) }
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
            // (one more screen of margin than before: the next block is built in slices, so it is asked for earlier)
            onContentYChanged: if (contentY + 2 * height > contentHeight - 400 && shown < apps.length) shown += 60
            SText { text: qsTr("DelayOS 앱"); font.pixelSize: 28; font.weight: Font.DemiBold }
            TabStrip { width: content.width; current: win.category; onPicked: (id) => win.category = id
                       model: (win.homeData ? win.homeData.categories : []).map(function(c) { return { id: c.id, label: c.label, count: c.count, icon: win.catIcons[c.id] || "tag", tone: win.catTones[c.id] || "" } }) }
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
                            text: qsTr("Windows 전용 앱은 딜레이엔진에서 실행됩니다. 딜레이스토어는 제작사 공식 사이트의 설치 파일만 내려받아 엽니다. 내려받은 .exe 파일을 두 번 클릭해도 딜레이엔진에서 열립니다. 모든 프로그램이 동작하는 것은 아닙니다.") }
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
            // idle | checking | ok | failed (offline: not "all up to date"). Updates are looked for only when the
            // person presses 업데이트 확인 (2026-12-09: nothing checks by itself, no network use on opening the page)
            property string updState: "idle"
            property bool loading: true
            function load(quiet) {
                if (!quiet) loading = true
                win.call("storeback.installed_apps", [], function(r) { ip.loading = false; if (Array.isArray(r) && !win.same(r, ip.apps)) { ip.apps = r; if (!quiet) listIn.play() } })
            }
            function checkUpd() {
                ip.updState = "checking"
                win.call("storeback.updates", [], function(r) {
                    ip.updState = Array.isArray(r) ? "ok" : "failed"
                    if (Array.isArray(r) && !win.same(r, ip.upd)) ip.upd = r })
            }
            function reshow() { contentY = 0; load(true) }
            Component.onCompleted: load()
            // hidden: reshow() loads the list when the page is shown again (the update check is a network
            // query, not something to run after every install while another page is up)
            // after an install or update: the list again, and the updates again only if they were looked for
            Connections { target: installer; function onFinished() { if (ip.visible) { ip.load(); if (ip.updState === "ok") ip.checkUpd() } } }
            Item { width: content.width; height: 44
                SText { text: qsTr("라이브러리"); font.pixelSize: 28; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
                SButton { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; implicitHeight: 34; radius: 17
                    visible: ip.upd.length > 0; kind: "accent"; icon: "view-refresh"; text: qsTr("모두 업데이트 (") + ip.upd.length + ")"
                    busy: store.jobs["__update__"] !== undefined; onClicked: { store.setJob("__update__", { frac: 0, text: "" }); installer.updateAll() } }
                SButton { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; implicitHeight: 34; radius: 17
                    visible: ip.upd.length === 0; kind: "ghost"; icon: "view-refresh"; text: qsTr("업데이트 확인")
                    busy: ip.updState === "checking"; onClicked: ip.checkUpd() }
            }
            // update state as a quiet line with an icon
            Row {
                spacing: 8
                SIcon { name: ip.upd.length ? "view-refresh" : ip.updState === "failed" ? "network-offline" : ip.updState === "idle" ? "view-refresh" : "g:check"; size: 14
                        tint: ip.upd.length ? Theme.accentText : ip.updState === "ok" ? Theme.success : Theme.text3; anchors.verticalCenter: parent.verticalCenter }
                SText { text: ip.loading ? qsTr("불러오는 중…") : ip.upd.length ? qsTr("업데이트 %1개를 사용할 수 있습니다").arg(ip.upd.length) : ip.updState === "idle" ? qsTr("업데이트는 [업데이트 확인]을 누를 때만 확인합니다") : ip.updState === "checking" ? qsTr("업데이트를 확인하는 중…") : ip.updState === "failed" ? qsTr("업데이트를 확인하지 못했습니다. 인터넷 연결을 확인하세요.") : qsTr("모든 앱이 최신 상태입니다"); role: "sub"; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter }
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
                                SText { text: win.srcShort(modelData.source, modelData.pkg) + (modelData.dev ? " · " + modelData.dev : ""); role: "sub"; font.pixelSize: 12; width: parent.width; elide: Text.ElideRight } }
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
