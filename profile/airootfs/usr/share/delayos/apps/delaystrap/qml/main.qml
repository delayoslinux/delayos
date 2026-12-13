// 하는 일: 로블록스 런처(DelayStrap) 창의 뼈대예요 — 왼쪽 메뉴, 위쪽 검색, 페이지 갈아 끼우기, Sober 설치·업데이트 진행.
// 부르는 곳: /usr/bin/delay-strap 이 syskit.run_app 으로 열어요(창이 이미 떠 있으면 인자만 넘겨받아요).
import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import DelayUI
import DelaySys

// 로블록스 (org.delayos.delaystrap): DelayOS's own launcher for Roblox in Sober. First run: one welcome screen
// (Wizard.qml); after that: 홈 (play, recent games, Sober status) and the settings pages. Pages are Loaders: only
// the open one exists, the first frame builds the sidebar and 홈 (or the welcome screen) and nothing else.
Window {
    id: app
    width: 980; height: Math.min(680, Screen.desktopAvailableHeight - 40)
    minimumWidth: 760; minimumHeight: 520
    visible: true
    title: "DelayStrap"
    color: Theme.windowBg

    // ---- state ------------------------------------------------------------------------------------
    property var ui: uiPrefs                      // ui.json, read before the first frame
    property var st: ({ installed: soberInstalled, version: "", cfg: {}, opts: {}, fflags: [], known: [], cfgError: "" })
    property bool wizard: !ui.setupDone && appArgs.indexOf("--settings") < 0 && appArgs.indexOf("--install") < 0
    property string page: appArgs.indexOf("--settings") >= 0 ? "sober" : "home"
    property string pendingUri: ""
    property bool playAfterInstall: false
    property int installAsk: 0                    // HomePage opens its install dialog when this changes
    property bool authCancelled: false            // the password prompt of a Sober update/repair/removal was dismissed
    property string job: ""                       // "install" | "update" | "repair" | "check" | ""
    property real frac: -1
    property string line: ""
    property string updateState: ""               // "" | "checking" | "none" | "available"
    // ---- guided Sober setup (first start): the backend drives these through setupEvent(); 홈's play card shows
    // them in place of the 플레이 button. Nothing here starts a process: this is only what the window shows.
    property bool setupActive: false
    property string setupStage: ""                // "install" | "terms" | "download" | "configure" | "start" | "manual" | "error"
    property string setupText: ""                 // the line under "Roblox Player" ("" = the stage's own default text)
    property real setupPercent: -1                // 0..100, below 0 = not known (the bar runs without a value)
    property bool consentWanted: false            // 홈 opens the consent dialog while this is true
    signal setupConsentAgreed()                   // [동의하고 계속]
    signal setupConsentManual()                   // [Sober에서 직접 설정]
    signal setupConsentCancelled()                // [취소], Esc, or 홈 was left while the dialog was open
    onSetupConsentAgreed: startSetup()
    // Sober's own first-start window, as before. Not through launch: it would send the start back here (--setup).
    onSetupConsentManual: { sys.detach(["flatpak", "run", "org.vinegarhq.Sober"].concat(pendingUri ? [pendingUri] : [])); pendingUri = "" }
    // stage "" or "done" ends the setup view; every other stage shows it ("error" keeps the text with a 닫기 button)
    function setupEvent(stage, text, percent) {
        var s = String(stage || "")
        if (s === "" || s === "done") { setupActive = false; setupStage = ""; setupText = ""; setupPercent = -1; return }
        var p = Number(percent)
        setupStage = s; setupText = String(text || ""); setupPercent = isNaN(p) || percent === undefined || percent === null ? -1 : Math.min(100, p)
        // 홈 is shown once, when the setup begins: later events do not pull a person back from another page
        if (!setupActive) { wizard = false; if (page !== "home") page = "home" }
        setupActive = true
    }
    function setupCancel() {
        var wasError = setupStage === "error"
        setupActive = false; setupStage = ""; setupText = ""; setupPercent = -1
        if (!wasError) { setupStopped = true; call("onboard.cancel", []) }
    }
    function openSetupConsent() { wizard = false; if (page !== "home") page = "home"; consentWanted = true }
    // weak PCs (DelayOS hardware tier low / potato): no background effects, no animated scrolling
    readonly property bool lowEnd: hwTier === "low" || hwTier === "potato"
    readonly property real zoom: Math.max(0.8, Math.min(1.5, (ui.zoom || 100) / 100))

    function call(name, args, cb) { sys.call(name, args || [], function(s) { var r = null; try { r = JSON.parse(s) } catch (e) {} if (cb) cb(r) }) }
    function load(cb) { call("dsback.status", [], function(r) { if (r && !r.error) app.st = r; if (cb) cb() }) }
    function setUi(k, v) { var u = Object.assign({}, ui); u[k] = v; ui = u; call("dsback.ui_set", [k, v]) }
    // a launch option written by a page that is being closed (배포's fields when another page is picked)
    function setOpt(k, v) { call("dsback.set_opt", [k, String(v)], function() { app.load() }) }
    function applyTheme() {
        var a = sys.accent(); if (a) Theme.accent = a
        Theme.dark = ui.theme === "dark" ? true : ui.theme === "light" ? false : sys.dark()
    }
    function handleArgs(args) {
        for (var i = 0; i < args.length; i++) {
            var a = String(args[i])
            if (a.indexOf("roblox:") === 0 || a.indexOf("roblox-player:") === 0) pendingUri = a
            if (a === "--install") { playAfterInstall = true; wizard = false; page = "home"; if (!st.installed) installAsk++ }
            if (a === "--settings") { wizard = false; page = "sober" }
            if (a === "--setup") { wizard = false; page = "home"; setupWanted = true }   // launch: Sober has no Roblox yet
        }
    }
    function play(uri) {
        if (!st.installed) { playAfterInstall = true; pendingUri = uri || ""; page = "home"; wizard = false; installAsk++; return }
        if (setupActive) return
        // Roblox not downloaded by Sober yet: the guided setup (apps/delaystrap/onboard.py) after the consent dialog
        call("onboard.need", [], function(r) {
            if (r && r.need) { pendingUri = uri || ""; openSetupConsent() } else launch(uri) })
    }
    property bool setupWanted: false              // started with --setup: 플레이 (and so the consent dialog) once the state is read
    property bool setupStopped: false             // 취소 was pressed during the guided setup
    function startSetup() {
        setupStopped = false; setupEvent("terms", "", -1)
        sys.spawn("sober-setup", ["/usr/bin/python3", "/usr/share/delayos/apps/delaystrap/onboard.py", "--agreed"])
    }
    function launch(uri) {
        sys.detach(["/usr/share/delayos/apps/delaystrap/launch", "--play"].concat(uri ? [uri] : []))
        // the link from the website has been used: before, every later 플레이 joined it again, and so did
        // starting DelayStrap from the menu (onActivated without arguments)
        if (uri && uri === pendingUri) pendingUri = ""
        toast.show(qsTr("Roblox를 시작합니다"), "g:check")
        if ((st.opts || {}).close !== "0") closeTimer.start()
    }
    Timer { id: closeTimer; interval: 900; onTriggered: app.close() }
    // desktop notification for long jobs (설정 › 알림), only when the window is not in front
    function notify(text) { if ((st.opts || {}).notify !== "0" && !app.active) sys.detach(["notify-send", "-a", "DelayStrap", "-i", "delayos-delaystrap", "DelayStrap", text]) }

    // libflatpak's own (English) error, said in Korean for the two causes a person can do something about:
    // Flathub cannot be reached, and the disk is full. Anything else is shown as it came.
    function installWhy(msg) {
        var m = String(msg || "")
        if (/[가-힣]/.test(m)) return m          // the installer already said it in Korean (stall, network, disk)
        if (/no space left|not enough (disk )?space|insufficient space/i.test(m)) return qsTr("저장 공간이 부족합니다. Sober에는 약 2GB가 필요합니다.")
        if (/could ?n[o']t resolve|could ?n[o']t connect|connection (refused|timed out|reset)|timed out|timeout|network is unreachable|name or service not known|temporary failure in name resolution|no route to host|while fetching|unable to load summary|failed to connect/i.test(m))
            return qsTr("Flathub에 연결하지 못했습니다. 인터넷 연결을 확인한 뒤 다시 시도하세요.")
        return ""
    }
    // Sober from Flathub: the Store's installer (libflatpak, real progress), system installation like the Store
    // where Sober is: a copy installed for this user only (flatpak install --user, by hand) was updated,
    // repaired and removed with --system, which failed ("완료하지 못했습니다") or installed a second copy
    function scopeArg() { return st.installed && !st.system ? "--user" : "--system" }
    function installSober() { job = "install"; frac = 0; line = qsTr("준비 중…"); installer.install("sober", "flathub", "org.vinegarhq.Sober") }
    function updateSober() { job = "update"; frac = -1; line = qsTr("업데이트를 확인하는 중…")
        sys.spawn("sober-update", ["flatpak", "update", "-y", "--noninteractive", scopeArg(), "org.vinegarhq.Sober"]) }
    function repairSober() { job = "repair"; frac = -1; line = qsTr("Sober를 다시 설치하는 중…")
        sys.spawn("sober-repair", ["flatpak", "install", "-y", "--noninteractive", "--reinstall", scopeArg(), "flathub", "org.vinegarhq.Sober"]) }
    function checkUpdate() { updateState = "checking"
        sys.spawn("sober-check", ["flatpak", "remote-ls", "--updates", scopeArg(), "--app", "--columns=application"]) }

    Component.onCompleted: { applyTheme(); handleArgs(appArgs); load(function() { if (app.setupWanted) { app.setupWanted = false; app.play(app.pendingUri) } }) }
    Connections {
        target: sys
        function onAccentChanged(a) { app.applyTheme() }
        function onDarkChanged(d) { app.applyTheme() }
        function onActivated(args) { app.handleArgs(args); app.raise(); app.requestActivate(); sys.raiseWindow()
            if (app.setupWanted) { app.setupWanted = false; app.play(app.pendingUri); return }
            if (app.pendingUri && app.st.installed && !app.playAfterInstall) app.play(app.pendingUri) }
        function onProcLine(id, l) {
            if (id === "sober-setup") {            // "EV <tab> stage <tab> percent <tab> text"
                var e = l.split("\t")
                if (e[0] === "EV" && !app.setupStopped) app.setupEvent(e[1], e[3] || "", parseFloat(e[2]))
                return
            }
            if (id === "sober-check") { if (l.indexOf("org.vinegarhq.Sober") >= 0) app.updateState = "available"; return }
            if (id !== "sober-update" && id !== "sober-repair" && id !== "sober-remove") return
            app.line = l
            if (/not authorized|dismissed|authentication.*(cancel|fail)/i.test(l)) app.authCancelled = true   // 12-10: flatpak's own polkit prompt
            var m = l.match(/(\d{1,3})%/)
            if (m) app.frac = Math.min(1, parseInt(m[1]) / 100)
        }
        function onProcDone(id, code) {
            if (id === "sober-setup") {            // onboard.py: 0 = Roblox is downloaded, 2 = stopped, else failed
                var stopped = app.setupStopped; app.setupStopped = false
                if (code === 0) { app.setupEvent("done"); app.load(function() { app.launch(app.pendingUri) }) }
                else if (stopped || code === 2) app.setupEvent("done")
                else if (app.setupStage !== "error") app.setupEvent("error", qsTr("Sober 설정을 끝내지 못했습니다. 다시 시도하세요."), -1)
                return
            }
            if (id === "sober-check") { if (app.updateState === "checking") app.updateState = code === 0 ? "none" : ""; return }
            if (id !== "sober-update" && id !== "sober-repair" && id !== "sober-remove") return
            app.job = ""; app.updateState = code === 0 ? "none" : app.updateState
            if (code !== 0 && app.authCancelled) { app.authCancelled = false; toast.show(qsTr("인증을 취소했어요"), "g:cross"); app.load(); return }
            app.authCancelled = false
            var msg = code === 0 ? ({ "sober-update": qsTr("Sober가 최신 버전입니다"), "sober-repair": qsTr("Sober를 다시 설치했습니다"), "sober-remove": qsTr("Sober를 제거했습니다") })[id] : qsTr("완료하지 못했습니다")
            toast.show(msg, code === 0 ? "g:check" : "g:cross"); app.notify(msg)
            app.load()
        }
    }
    Connections {
        target: installer
        function onProgress(key, f, text) { if (key === "sober") { app.frac = f; app.line = text } }
        function onFinished(key, ok, msg) {
            if (key !== "sober") return
            app.job = ""
            app.load(function() {
                app.notify(ok ? qsTr("Sober를 설치했습니다") : qsTr("Sober를 설치하지 못했습니다"))
                if (ok) { toast.show(qsTr("Sober를 설치했습니다"), "g:check"); if (app.playAfterInstall) { app.playAfterInstall = false; app.play(app.pendingUri) } }
                else { app.playAfterInstall = false; toast.show(app.installWhy(msg) || qsTr("설치하지 못했습니다"), "g:cross") }   // 12-10: a later Play from the website starts again
            })
            if (!ok) app.line = app.installWhy(msg) || msg
        }
    }

    // ---- optional background (every effect off by default; nothing is built while all are off) ----
    Loader {
        anchors.fill: parent
        // 주의(성능): 이걸 바꾸면 느려져요 — 효과가 모두 꺼져 있으면 Backdrop.qml 을 아예 만들지 않아요
        active: !app.lowEnd && (app.ui.snow || app.ui.glow || (app.ui.bg !== "" && (app.ui.bgEverywhere || app.wizard || app.page === "home")))
        source: "Backdrop.qml"
    }

    // ---- navigation: sidebar groups, back / forward history, search over every page's rows -------------
    readonly property var nav: [
        { g: qsTr("기본"), items: [{ id: "home", t: qsTr("홈"), i: "g:gamepad" }, { id: "integr", t: qsTr("연동 기능"), i: "g:web" },
                             { id: "deploy", t: qsTr("배포"), i: "g:power" }, { id: "look", t: qsTr("외관"), i: "g:contrast" }] },
        { g: qsTr("구성"), items: [{ id: "roblox", t: qsTr("Roblox 설정 · FPS"), i: "g:sun" }, { id: "flagset", t: qsTr("FastFlag 설정"), i: "g:sun" }, { id: "flags", t: qsTr("FastFlag 편집기"), i: "g:terminal" },
                             { id: "mods", t: qsTr("모드"), i: "g:cursor" }, { id: "ext", t: qsTr("확장 기능"), i: "g:package" },
                             { id: "manager", t: qsTr("관리자"), i: "g:hdd" }, { id: "sober", t: qsTr("설정"), i: "g:monitor" }] },
        { g: qsTr("더 보기"), items: [{ id: "shortcuts", t: qsTr("바로 가기"), i: "g:swap" }, { id: "news", t: qsTr("뉴스"), i: "g:bag" },
                               { id: "about", t: qsTr("정보"), i: "g:shield" }] }
    ]
    readonly property var files: ({ home: "HomePage.qml", integr: "IntegrationPage.qml", deploy: "LaunchPage.qml", look: "LookPage.qml",
                                    roblox: "RobloxPage.qml", flagset: "FlagSetPage.qml", flags: "FlagsPage.qml", mods: "ModsPage.qml", ext: "ExtPage.qml",
                                    manager: "ManagerPage.qml", sober: "SoberPage.qml", shortcuts: "ShortcutsPage.qml",
                                    news: "NewsPage.qml", about: "AboutPage.qml" })
    // search index: words -> page (static, so typing costs a filter over ~60 short strings)
    // 주의(성능): 이걸 바꾸면 느려져요 — 검색 목록은 미리 적어 둔 고정 목록이라 글자마다 짧은 글 몇십 개만 훑어요
    readonly property var index: [
        [qsTr("플레이 실행 게임 시작 Sober 상태"), "home"],  [qsTr("MangoHud 오버레이 FPS 표시"), "sober"], [qsTr("XWayland로 실행 X11"), "sober"], [qsTr("최근 플레이 최근에 한 게임 플레이 시간 기록 지우기"), "home"],
        [qsTr("최근 플레이 기록 게임 이름 가져오기 roblox.com"), "integr"], [qsTr("게임 참가 나가기 알림"), "integr"], [qsTr("Discord 디스코드 상태 표시 참가"), "integr"], [qsTr("서버 위치"), "integr"],
        [qsTr("사용자 정의 연동 프로그램 함께 실행"), "integr"], [qsTr("수직 동기화 vsync 지연"), "deploy"], [qsTr("gamescope 전체 화면"), "deploy"],
        [qsTr("CPU 코어 제한 affinity"), "deploy"], [qsTr("메모리 제한"), "deploy"], [qsTr("다른 Roblox 종료"), "deploy"], [qsTr("캐시 정리 로그 정리"), "deploy"],
        [qsTr("NVIDIA 대기 프레임 스레드 최적화"), "deploy"], [qsTr("눈 효과 그러데이션 배경 이미지 GIF"), "look"], [qsTr("테마 강조 색 확대 축소 스크롤"), "look"],
        [qsTr("MSAA 안티앨리어싱 텍스처 품질 하늘 회색 풀 거리 LOD 복셀 조명"), "flagset"], [qsTr("FastFlag 플래그 추가 삭제 편집기"), "flags"],
        [qsTr("커서 사망 효과음 oof 모드 폴더"), "mods"], [qsTr("Rojo Vinegar 확장"), "ext"], [qsTr("Sober 설치 업데이트 복구 제거 버전 저장 공간"), "manager"],
        [qsTr("프리셋 저지연 렌더러 Vulkan OpenGL 그래픽 최적화 GameMode HiDPI"), "sober"], [qsTr("게임패드 콘솔 모바일 터치 libsecret 로그인"), "sober"],
        [qsTr("설정 파일 백업 초기화 내보내기 가져오기 프로필 알림"), "sober"], [qsTr("바탕화면 시작 메뉴 바로 가기 Place ID 비공개 서버"), "shortcuts"],
        [qsTr("FPS 제한 해제 프레임 속도 FramerateCap GlobalBasicSettings Roblox 설정 파일 마우스 감도 소리"), "roblox"],
        [qsTr("뉴스 업데이트 소식"), "news"], [qsTr("정보 라이선스 약관"), "about"]
    ]
    property var back: []
    property var fwd: []
    function go(p) { if (p === page) return; back = back.concat([page]).slice(-30); fwd = []; page = p }
    function goBack() { if (!back.length) return; fwd = fwd.concat([page]); page = back[back.length - 1]; back = back.slice(0, -1) }
    function goFwd() { if (!fwd.length) return; back = back.concat([page]); page = fwd[fwd.length - 1]; fwd = fwd.slice(0, -1) }
    function titleOf(id) { for (var i = 0; i < nav.length; i++) for (var j = 0; j < nav[i].items.length; j++) if (nav[i].items[j].id === id) return nav[i].items[j].t; return id }
    readonly property string version: "1.0"

    // ---- content, scaled by 페이지 확대/축소 (also Ctrl + mouse wheel) ------------------------------------
    Item {
        id: zoomed
        width: app.width / app.zoom; height: app.height / app.zoom
        transform: Scale { xScale: app.zoom; yScale: app.zoom }
        WheelHandler {
            acceptedModifiers: Qt.ControlModifier
            onWheel: function(ev) { var z = Math.max(80, Math.min(150, (app.ui.zoom || 100) + (ev.angleDelta.y > 0 ? 10 : -10))); app.setUi("zoom", z) }
        }

        Loader {
            anchors.fill: parent
            active: app.wizard
            source: "Wizard.qml"
        }

        TSidebarLayout {
            id: mainUi
            anchors.fill: parent
            visible: !app.wizard
            TPageIn { target: mainUi }          // leaving the welcome screen: the launcher fades up instead of popping in
            sidebarWidth: 232
            sidebarColor: "transparent"; contentColor: "transparent"
            sidebar: [
                Column {
                    x: 12; y: 12; width: parent.width - 24; spacing: 1
                    Row {
                        spacing: 10; leftPadding: 6; bottomPadding: 10
                        SAppIcon { source: "delayos-delaystrap"; size: 30 }
                        SText { text: "DelayStrap"; font.pixelSize: 17; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
                    }
                    Repeater {
                        model: app.nav
                        Column {
                            width: parent.width; spacing: 1
                            property bool open: modelData.g !== qsTr("더 보기") || app.moreOpen || modelData.items.some(function(x) { return x.id === app.page })
                            SText { text: modelData.g + (modelData.g === qsTr("더 보기") ? (parent.open ? "  ˄" : "  ˅") : ""); role: "sub"; leftPadding: 10; topPadding: 10; bottomPadding: 4
                                    // keyboard: the 더 보기 header is a Tab stop (Enter / Space open and close it); without it
                                    // 바로 가기 / 뉴스 / 정보 could not be reached without the mouse
                                    MouseArea { id: moreMa; anchors.fill: parent; enabled: modelData.g === qsTr("더 보기")
                                                activeFocusOnTab: enabled; onActiveFocusChanged: Theme.focusRing(parent, activeFocus)
                                                Keys.onPressed: (e) => Theme.keyClick(e, moreMa)
                                                cursorShape: Qt.PointingHandCursor; onClicked: app.moreOpen = !app.moreOpen } }
                            Repeater {
                                model: parent.open ? modelData.items : []
                                TNavItem {
                                    width: parent.width; style: "settings"; implicitHeight: 36
                                    text: modelData.t; selected: app.page === modelData.id
                                    leading: Component { SIcon { name: modelData.i; size: 16; tint: app.page === modelData.id ? Theme.accent : Theme.text2 } }
                                    onClicked: app.go(modelData.id)
                                }
                            }
                        }
                    }
                }
            ]
            content: [
                // top bar: back / forward, page name, search, version
                RowLayout {
                    id: top
                    x: 20; y: 10; width: parent.width - 40; height: 34; spacing: 6
                    SButton { icon: "arrow-left"; implicitWidth: 32; implicitHeight: 30; enabled: app.back.length > 0; onClicked: app.goBack() }
                    SButton { icon: "arrow-right"; implicitWidth: 32; implicitHeight: 30; enabled: app.fwd.length > 0; onClicked: app.goFwd() }
                    SText { text: app.titleOf(app.page); role: "sub"; Layout.leftMargin: 6 }
                    Item { Layout.fillWidth: true }
                    SField {
                        id: search; implicitWidth: 240; placeholder: qsTr("설정 검색")
                        onQueryChanged: app.query = query
                        onAccepted: { var h = app.hits(); if (h.length) { app.go(h[0][1]); text = "" } }
                        onEscaped: text = ""
                    }
                    Rectangle { implicitWidth: ver.implicitWidth + 16; implicitHeight: 22; radius: 11; color: Theme.accentSoft
                        SText { id: ver; anchors.centerIn: parent; text: "v" + app.version; font.pixelSize: 11; color: Theme.accentText } }
                },
                Loader {
                    id: pageL
                    // the first page is built right after the first frame (sidebar and top bar show at once);
                    // later page switches are synchronous, so there is never an empty frame between two pages
                    anchors { left: parent.left; right: parent.right; top: top.bottom; bottom: parent.bottom }
                    // 주의(성능): 이걸 바꾸면 느려져요 — 지금 보는 페이지 하나만 만들어요. 첫 페이지만 비동기라 창이 먼저 떠요
                    asynchronous: true
                    source: app.files[app.page]
                    // a page switch: the new page is complete in the first frame and fades up from 35 % (Theme.pageMs;
                    // no scale: a scaled first frame cost the CPU scene graph 1.5-2 ms); the first page comes unanimated
                    onLoaded: { if (!asynchronous) pageIn.play(); asynchronous = false }
                    SAppear { id: pageIn; target: pageL; duration: Theme.pageMs }
                },
                // search results: built only while typing
                Loader {
                    // 주의(성능): 이걸 바꾸면 느려져요 — 검색 결과 상자는 글자를 치는 동안에만 만들어요
                    active: app.query.length > 0
                    // 12-10: mapToItem() is not a binding: the widths make it follow a resized window or a new scale
                    x: (top.width, search.width, app.width, search.mapToItem(parent, 0, 0).x); y: top.y + top.height + 4; z: 50
                    sourceComponent: resultsBox
                }
            ]
        }
    }
    function hits() { var q = query.toLowerCase(); return q ? index.filter(function(e) { return e[0].toLowerCase().indexOf(q) >= 0 }) : [] }
    Component {
        id: resultsBox
                Rectangle {
                    id: resultsCard
                    width: 280; height: Math.min(300, results.contentHeight + 12); radius: Theme.rSm
                    color: Theme.popupBg; border.width: 1; border.color: Theme.popupRim
                    // drops 6 px into place from under the field while it fades up (Theme.fastMs)
                    transform: Translate { id: resultsShift }
                    SAppear { id: resultsIn; target: resultsCard; shift: resultsShift; dy: -6; duration: Theme.fastMs }
                    Component.onCompleted: resultsIn.play()
                    ListView {
                        id: results
                        anchors.fill: parent; anchors.margins: 6; clip: true
                        model: app.hits()
                        delegate: Rectangle {
                            width: results.width; height: 34; radius: Theme.rSm; color: rma.containsMouse ? Theme.hover : "transparent"
                            Column { x: 10; anchors.verticalCenter: parent.verticalCenter
                                SText { text: app.titleOf(modelData[1]) }
                                SText { text: modelData[0]; role: "sub"; font.pixelSize: 11; width: results.width - 20; elide: Text.ElideRight } }
                            MouseArea { id: rma; anchors.fill: parent; hoverEnabled: true; onClicked: { app.go(modelData[1]); search.text = "" } }
                        }
                        SText { visible: results.count === 0; text: qsTr("결과 없음"); role: "sub"; x: 6; y: 4 }
                    }
                }
    }
    property bool moreOpen: false
    property string query: ""
    SToast { id: toast }
}
