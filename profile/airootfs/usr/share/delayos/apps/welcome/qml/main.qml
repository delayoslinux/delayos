// 하는 일: 처음 로그인하면 뜨는 "시작하기" 마법사예요 — 브라우저와 Windows/Android 앱 지원을 골라 설치해요.
// 부르는 곳: /usr/bin/delay-welcome (인자 없이. 로그인할 때는 /usr/lib/delayos/delay-welcome-session 이 --autostart 로 실행).
import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import DelayUI
import DelaySys

// 시작하기 (Welcome): first sign-in wizard in the installer card style (§9.9, §11).
// Pages: 0 소개 → 1 브라우저 → 2 앱 지원 → 3 설정 중 → 4 완료 + 둘러보기 (TipsPage.qml; 건너뛰기 goes there too)
Window {
    id: win
    width: Math.min(1035, Screen.desktopAvailableWidth - 40)
    height: Math.min(714, Screen.desktopAvailableHeight - 40)
    minimumWidth: 760; minimumHeight: 560
    visible: true
    title: qsTr("시작하기")
    color: Theme.dark ? "#1C1C1F" : "#F3F3F5"

    property int pageIdx: 0
    property var browsers: [
        { id: "com.google.Chrome", repo: "", name: "Google Chrome", desc: qsTr("Google 계정과 동기화되는 웹 브라우저"), icon: "/var/lib/flatpak/appstream/flathub/x86_64/active/icons/128x128/com.google.Chrome.png" },
        { id: "org.mozilla.firefox", repo: "firefox", name: "Firefox", desc: qsTr("빠르고 개인 정보를 보호하는 웹 브라우저"), icon: "firefox" },
        { id: "com.brave.Browser", repo: "", name: "Brave", desc: qsTr("광고와 추적기를 차단하는 브라우저"), icon: "/var/lib/flatpak/appstream/flathub/x86_64/active/icons/128x128/com.brave.Browser.png" },
        { id: "com.microsoft.Edge", repo: "", name: "Microsoft Edge", desc: qsTr("Windows에서 쓰던 브라우저"), icon: "/var/lib/flatpak/appstream/flathub/x86_64/active/icons/128x128/com.microsoft.Edge.png" },
        { id: "com.opera.Opera", repo: "", name: "Opera", desc: qsTr("무료 VPN과 사이드바가 있는 브라우저"), icon: "/var/lib/flatpak/appstream/flathub/x86_64/active/icons/128x128/com.opera.Opera.png" },
        { id: "com.vivaldi.Vivaldi", repo: "", name: "Vivaldi", desc: qsTr("탭과 화면을 마음대로 꾸미는 브라우저"), icon: "/var/lib/flatpak/appstream/flathub/x86_64/active/icons/128x128/com.vivaldi.Vivaldi.png" },
        { id: "", repo: "", name: qsTr("나중에 고르기"), desc: qsTr("브라우저 없이 계속합니다. 딜레이스토어에서 언제든 설치할 수 있습니다."), icon: "", skip: true }
    ]
    property bool online: true   // pkgs.online(): no network means no browser can be installed now
    property int browser: 0
    property bool wantWindows: true
    property bool wantAndroid: false
    property var installedPk: []
    property var installedFp: []
    property var steps: []       // [{label, key, state: wait|run|ok|fail}]
    property int stepIdx: -1
    property real stepFrac: 0
    property bool skipped: false   // 건너뛰기: straight to the tips page (4), without the "all set" heading

    // Only the first page is built before the window appears. Pages 1 to 4 are built one after the other
    // once it is up (one per tick, so a click never waits for more than one of them), or at once when
    // they are reached first.
    // 주의(성능): 이걸 바꾸면 느려져요 — 첫 페이지만 먼저 만들고, 나머지는 창이 뜬 뒤 0.25초마다 하나씩 미리 만들어요(4번 하고 멈춤)
    property int warmed: 0
    Timer { interval: 250; running: true; repeat: true; onTriggered: { win.warmed += 1; if (win.warmed >= 4) stop() } }

    function call(name, args, cb) { sys.call(name, args || [], function(s) { var r = null; try { r = JSON.parse(s) } catch (e) {} if (cb) cb(r) }) }
    function has(b) { return (b.repo && installedPk.indexOf(b.repo) >= 0) || installedFp.indexOf(b.id.toLowerCase()) >= 0 }
    Component.onCompleted: {
        var _ac = sys.accent(); if (_ac) Theme.accent = _ac; Theme.dark = sys.dark()
        call("storeback.installed_ids", [], function(r) { if (r && r.repo) { win.installedPk = r.repo; win.installedFp = r.flatpak } })
        call("pkgs.online", [], function(r) { win.online = r !== false; if (!win.online) win.browser = win.browsers.length - 1 })
    }

    function start() {
        var s = []
        var b = browsers[browser]
        if (!b.skip && online) {
            if (!has(b)) s.push({ label: qsTr("%1 설치").arg(b.name), key: "browser", src: b.repo ? "repo" : "flathub", pkg: b.repo || b.id, state: "wait" })
            s.push({ label: qsTr("기본 브라우저로 설정"), key: "default", state: "wait" })
        }
        if (wantWindows) s.push({ label: qsTr("Windows 앱 지원 설치"), key: "windows", src: "repo", pkg: "wine wine-mono wine-gecko winetricks umu-launcher", state: "wait" })
        if (wantAndroid) s.push({ label: qsTr("Android 앱 지원 준비"), key: "android", src: "repo", pkg: "waydroid", state: "wait" })
        steps = s
        pageIdx = 3
        runStep(0)
    }
    // 배열을 새로 만들어 넣어야 화면이 바뀐 걸 알아채요(안의 값만 고치면 화면은 그대로예요)
    function setState(i, st) { var s = steps.slice(); s[i] = Object.assign({}, s[i], { state: st }); steps = s }
    function runStep(i) {
        stepIdx = i; stepFrac = 0
        if (i >= steps.length) { finish(); return }
        var st = steps[i]
        setState(i, "run")
        if (st.key === "default") {
            var b = browsers[browser]
            var did = b.repo && installedPk.indexOf(b.repo) >= 0 ? b.repo : b.id
            call("pkgs.set_browser", [did + ".desktop"], function() { win.setState(i, "ok"); win.runStep(i + 1) })
            return
        }
        if (st.key === "android" && installedPk.indexOf("waydroid") >= 0) { setState(i, "ok"); runStep(i + 1); return }
        if (st.src === "repo") installer.install(st.key, "repo", st.pkg)
        else installer.install(st.key, "flathub", st.pkg)
    }
    function finish() {
        // 이 값(Welcome/Done)이 true 면 다음 로그인부터 마법사가 다시 뜨지 않아요(delay-welcome --autostart 가 확인해요)
        sys.kwrite("delayosrc", "Welcome", "Done", "true")
        sys.kwrite("delayosrc", "AppSupport", "Windows", wantWindows ? "true" : "false")
        sys.kwrite("delayosrc", "AppSupport", "Android", wantAndroid ? "true" : "false")
        pageIdx = 4
    }
    Connections {
        target: installer
        function onProgress(key, frac, text) { if (win.stepIdx >= 0 && win.steps[win.stepIdx] && win.steps[win.stepIdx].key === key) win.stepFrac = Math.max(0, frac) }
        function onFinished(key, ok, msg) {
            if (win.stepIdx < 0 || !win.steps[win.stepIdx] || win.steps[win.stepIdx].key !== key) return
            win.setState(win.stepIdx, ok ? "ok" : "fail")
            win.runStep(win.stepIdx + 1)
        }
    }

    // ---- stepper (pages 1-2) ------------------------------------------------------
    Row {
        id: stepper
        visible: win.pageIdx === 1 || win.pageIdx === 2
        anchors.horizontalCenter: parent.horizontalCenter
        y: 28
        spacing: 14
        TPageIn { target: stepper; fromScale: 1 }      // fades in with the first wizard page (opacity only)
        Repeater {
            model: [qsTr("브라우저"), qsTr("앱 지원"), qsTr("완료")]
            Row {
                spacing: 6
                readonly property int st: index + 1 < win.pageIdx ? 0 : index + 1 === win.pageIdx ? 1 : 2
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.st === 1 ? 30 : 9; height: 9; radius: 4.5
                    color: parent.st === 1 ? Theme.accent : parent.st === 0 ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.45) : "#505056"
                }
                SText { text: modelData; font.pixelSize: 12; font.weight: parent.st === 1 ? Font.DemiBold : Font.Normal
                    color: parent.st === 1 ? Theme.text1 : parent.st === 0 ? Theme.text2 : Theme.text3 }
            }
        }
    }

    // ---- pages ------------------------------------------------------------------------
    Item {
        id: body
        width: 640
        // next / previous page: the new page is there in the first frame and settles in from the side it
        // comes from (opacity + translation of the page area)
        transform: Translate { id: bodyShift; x: 0 }
        property int lastIdx: 0
        Connections {
            target: win
            function onPageIdxChanged() {
                if (Theme.motion > 0) {
                    bodyIn.stop(); bodyIn.dir = win.pageIdx >= body.lastIdx ? 1 : -1
                    body.opacity = 0.3; bodyShift.x = 24 * bodyIn.dir
                    // 주의(성능): 이걸 바꾸면 느려져요 — 움직임은 다음 프레임부터 시작해요. 여기서 바로 시작하면 새 페이지의 첫 프레임이 늦어요
                    Theme.startAfterFrame(body, bodyIn)       // (moves from the next frame: started here it held up the first one)
                }
                body.lastIdx = win.pageIdx
            }
        }
        ParallelAnimation {
            id: bodyIn
            property int dir: 1
            NumberAnimation { target: body; property: "opacity"; to: 1; duration: Theme.pageMs; easing.type: Easing.OutCubic }
            NumberAnimation { target: bodyShift; property: "x"; to: 0; duration: Theme.pageMs; easing.type: Easing.OutCubic }
        }
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top; anchors.bottom: parent.bottom
        anchors.topMargin: 80; anchors.bottomMargin: 96

        // 0: intro
        ColumnLayout {
            visible: win.pageIdx === 0
            anchors.centerIn: parent
            width: parent.width
            spacing: 14
            Image { Layout.alignment: Qt.AlignHCenter; source: "file:///usr/share/delayos/logo/delayos.svg"; sourceSize: Qt.size(168, 168); Layout.preferredWidth: 84; Layout.preferredHeight: 84 }
            SText { Layout.alignment: Qt.AlignHCenter; text: qsTr("DelayOS에 오신 것을 환영합니다"); font.pixelSize: 28; font.weight: Font.DemiBold }
            SText { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; role: "sub"; font.pixelSize: 14; lineHeight: 1.3
                text: qsTr("몇 가지만 고르면 바로 쓸 수 있습니다. 웹 브라우저와 Windows 또는 Android 앱 지원을 선택하세요. 나중에 설정에서 언제든 바꿀 수 있습니다.") }
            Item { height: 8; width: 1 }
            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                width: 170; height: 46; radius: Theme.rSm; color: sma.containsMouse ? Qt.lighter(Theme.accent, 1.06) : Theme.accent
                Row { anchors.centerIn: parent; spacing: 8
                    SIcon { name: "go-next"; size: 15; tint: Theme.textOnAccent; anchors.verticalCenter: parent.verticalCenter }
                    SText { text: qsTr("시작하기"); color: Theme.textOnAccent; font.pixelSize: 14; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter } }
                MouseArea { id: sma; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, sma); anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: win.pageIdx = 1 }
            }
        }

        // 1: browser
        Loader {
            anchors.fill: parent
            active: win.pageIdx === 1 || win.warmed >= 1
            visible: win.pageIdx === 1
            sourceComponent: Item { ColumnLayout {
            visible: win.pageIdx === 1
            width: parent.width
            spacing: 12
            SText { Layout.alignment: Qt.AlignHCenter; text: qsTr("어떤 웹 브라우저를 쓸까요?"); font.pixelSize: 28; font.weight: Font.DemiBold }
            SText { Layout.alignment: Qt.AlignHCenter; text: win.online ? qsTr("고른 브라우저가 설치되고 기본 브라우저가 됩니다.") : qsTr("브라우저를 설치하려면 인터넷에 연결하세요. 지금은 건너뛰고 나중에 딜레이스토어에서 설치할 수 있습니다."); role: "sub"; font.pixelSize: 14; wrapMode: Text.WordWrap; horizontalAlignment: Text.AlignHCenter; Layout.maximumWidth: 560 }
            Item { height: 8; width: 1 }
            Repeater {
                model: win.browsers
                Rectangle {
                    id: bcard
                    Layout.fillWidth: true; Layout.preferredHeight: 54; radius: 10
                    readonly property bool sel: win.browser === index
                    enabled: win.online || !!modelData.skip
                    opacity: enabled ? 1 : 0.45
                    // the chosen card has its ring at once and settles from a hair smaller (scale only)
                    onSelChanged: if (sel && Theme.motion > 0) bpop.restart()
                    NumberAnimation { id: bpop; target: bcard; property: "scale"; from: 0.985; to: 1; duration: Theme.fastMs; easing.type: Easing.OutCubic }
                    color: bma.containsMouse && !sel ? Theme.cardHover : Theme.card
                    border.width: sel ? 1.5 : 0; border.color: Theme.accent
                    RowLayout {
                        anchors.fill: parent; anchors.leftMargin: 18; anchors.rightMargin: 18; spacing: 14
                        SCheck { radio: true; checked: parent.parent.sel; onToggled: win.browser = index }
                        SAppIcon { size: 30; source: modelData.icon; fallback: modelData.skip ? "go-next-skip" : "internet-web-browser" }
                        ColumnLayout { spacing: 2; Layout.fillWidth: true
                            SText { text: modelData.name; font.pixelSize: 14; font.weight: Font.DemiBold; Layout.fillWidth: true; elide: Text.ElideRight }
                            SText { text: modelData.desc; role: "sub"; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight } }
                        Rectangle { visible: win.has(modelData); height: 22; width: instT.implicitWidth + 16; radius: 11; color: Theme.accentSoft
                            SText { id: instT; anchors.centerIn: parent; text: qsTr("설치됨"); color: Theme.accent; font.pixelSize: 11 } }
                    }
                    MouseArea { id: bma; anchors.fill: parent; hoverEnabled: true; onClicked: win.browser = index }
                }
            }
        } }
        }

        // 2: app support
        Loader {
            anchors.fill: parent
            active: win.pageIdx === 2 || win.warmed >= 2
            visible: win.pageIdx === 2
            sourceComponent: Item { ColumnLayout {
            visible: win.pageIdx === 2
            width: parent.width
            spacing: 12
            SText { Layout.alignment: Qt.AlignHCenter; text: qsTr("어떤 앱을 실행할까요?"); font.pixelSize: 28; font.weight: Font.DemiBold }
            SText { Layout.alignment: Qt.AlignHCenter; text: qsTr("Linux 앱은 이미 준비되어 있습니다. 필요하면 다른 플랫폼의 앱도 추가하세요."); role: "sub"; font.pixelSize: 14 }
            Item { height: 8; width: 1 }
            Repeater {
                model: [
                    { key: "win", title: qsTr("Windows 앱"), badge: qsTr("추천"), icon: "window-duplicate", color: "#24A77A",
                      desc: qsTr("Windows 프로그램(.exe, .msi)과 게임을 두 번 클릭해서 실행합니다. Wine과 Proton을 사용하며 약 700 MB가 필요합니다.") },
                    { key: "and", title: qsTr("Android 앱"), badge: "", icon: "g:apk", color: "#3DDC84",
                      desc: qsTr("F-Droid와 .apk 파일의 Android 앱을 각각의 창에서 실행합니다. 처음 열 때 Android를 내려받습니다(약 1 GB).") }
                ]
                Rectangle {
                    id: acard
                    Layout.fillWidth: true; Layout.preferredHeight: 120; radius: Theme.rMd
                    readonly property bool sel: modelData.key === "win" ? win.wantWindows : win.wantAndroid
                    onSelChanged: if (sel && Theme.motion > 0) apop.restart()
                    NumberAnimation { id: apop; target: acard; property: "scale"; from: 0.985; to: 1; duration: Theme.fastMs; easing.type: Easing.OutCubic }
                    color: Theme.card
                    border.width: sel ? 1.5 : 0; border.color: Theme.accent
                    RowLayout {
                        anchors.fill: parent; anchors.margins: 20; spacing: 16
                        SCheck { checked: parent.parent.sel; Layout.alignment: Qt.AlignTop; Layout.topMargin: 4
                            onToggled: (on) => { if (modelData.key === "win") win.wantWindows = on; else win.wantAndroid = on } }
                        STile { icon: modelData.icon; glyph: modelData.color; size: 40; Layout.alignment: Qt.AlignTop }
                        ColumnLayout { spacing: 6; Layout.fillWidth: true; Layout.alignment: Qt.AlignTop
                            Row { spacing: 8
                                SText { text: modelData.title; font.pixelSize: 15; font.weight: Font.DemiBold }
                                Rectangle { visible: modelData.badge !== ""; height: 20; width: bt.implicitWidth + 14; radius: 10; color: Theme.accentSoft; anchors.verticalCenter: parent.verticalCenter
                                    SText { id: bt; anchors.centerIn: parent; text: modelData.badge; color: Theme.accent; font.pixelSize: 11 } } }
                            SText { text: modelData.desc; role: "sub"; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true; lineHeight: 1.2 } }
                    }
                    MouseArea { anchors.fill: parent; z: -1; onClicked: { if (modelData.key === "win") win.wantWindows = !win.wantWindows; else win.wantAndroid = !win.wantAndroid } }
                }
            }
        } }
        }

        // 3: applying
        Loader {
            anchors.fill: parent
            active: win.pageIdx === 3 || win.warmed >= 3
            visible: win.pageIdx === 3
            sourceComponent: Item { ColumnLayout {
            visible: win.pageIdx === 3
            anchors.centerIn: parent
            width: parent.width
            spacing: 18
            Item {
                Layout.alignment: Qt.AlignHCenter
                width: 104; height: 104
                Canvas {
                    id: ring; anchors.fill: parent
                    property real frac: win.steps.length ? (Math.max(0, win.stepIdx) + win.stepFrac) / win.steps.length : 0
                    onFracChanged: requestPaint()
                    onPaint: { var c = getContext("2d"); c.reset(); c.lineWidth = 6; c.lineCap = "round"
                        c.strokeStyle = "#3A3A3F"; c.beginPath(); c.arc(52, 52, 47, 0, Math.PI * 2); c.stroke()
                        c.strokeStyle = Theme.accent; c.beginPath(); c.arc(52, 52, 47, -Math.PI / 2, -Math.PI / 2 + Math.PI * 2 * frac); c.stroke() }
                }
                SText { anchors.centerIn: parent; text: Math.round(ring.frac * 100) + "%"; font.pixelSize: 30; font.weight: Font.Light }
            }
            SText { Layout.alignment: Qt.AlignHCenter; text: qsTr("DelayOS를 준비하고 있습니다"); font.pixelSize: 18; font.weight: Font.DemiBold }
            ColumnLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: 10
                Repeater {
                    model: win.steps
                    Row {
                        spacing: 10
                        Rectangle { id: mark; width: 22; height: 22; radius: 11; anchors.verticalCenter: parent.verticalCenter
                            // win.steps is a new array at every state change, so every row is built again: only the
                            // step that just ended (check / cross) and the one that just started pop in (scale only)
                            Component.onCompleted: if (Theme.motion > 0 && (index === win.stepIdx || index === win.stepIdx - 1) && modelData.state !== "wait") markIn.start()
                            NumberAnimation { id: markIn; target: mark; property: "scale"; from: 0.6; to: 1; duration: Theme.fastMs; easing.type: Easing.OutBack }
                            color: modelData.state === "ok" ? Theme.accentSoft : modelData.state === "fail" ? Qt.rgba(0.9,0.3,0.3,0.2) : "transparent"
                            border.width: modelData.state === "wait" ? 1.5 : 0; border.color: "#505056"
                            SSpinner { anchors.centerIn: parent; size: 18; visible: modelData.state === "run"; running: visible }
                            SIcon { anchors.centerIn: parent; size: 12; visible: modelData.state === "ok" || modelData.state === "fail"
                                name: modelData.state === "ok" ? "g:check" : "g:cross"; tint: modelData.state === "ok" ? Theme.accent : "#E5484D" } }
                        SText { text: modelData.label + (modelData.state === "fail" ? qsTr(" — 나중에 설정에서 다시 시도하세요") : ""); font.pixelSize: 14; anchors.verticalCenter: parent.verticalCenter
                            color: modelData.state === "wait" ? Theme.text3 : Theme.text1 }
                    }
                }
            }
        } }
        }

        // 4: done + "Getting around" (TipsPage.qml, also `delay-welcome --tips`)
        Loader {
            anchors.fill: parent
            active: win.pageIdx === 4 || win.warmed >= 4
            visible: win.pageIdx === 4
            sourceComponent: Item {
                TipsPage {
                    visible: win.pageIdx === 4
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: parent.top; anchors.topMargin: -36
                    heading: win.skipped ? qsTr("DelayOS 둘러보기") : qsTr("모두 준비되었습니다")
                }
            }
        }
    }

    // ---- bottom buttons (32 px from the edges) ----------------------------------------------
    Row {
        id: navRow
        anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 32
        spacing: 10
        visible: win.pageIdx !== 0 && win.pageIdx !== 3
        TPageIn { target: navRow; fromScale: 1 }       // back with the page after 소개 / 설정 중 (opacity only)
        Rectangle {
            visible: win.pageIdx === 1 || win.pageIdx === 2
            width: 96; height: 40; radius: Theme.rSm; color: bkma.containsMouse ? Qt.rgba(1,1,1,0.1) : Qt.rgba(1,1,1,0.06)
            SText { anchors.centerIn: parent; text: qsTr("뒤로"); font.pixelSize: 14 }
            MouseArea { id: bkma; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, bkma); anchors.fill: parent; hoverEnabled: true; onClicked: win.pageIdx -= 1 }
        }
        Rectangle {
            width: pr.implicitWidth + 36; height: 40; radius: Theme.rSm; color: pma.containsMouse ? Qt.lighter(Theme.accent, 1.06) : Theme.accent
            Row { id: pr; anchors.centerIn: parent; spacing: 8
                SIcon { name: win.pageIdx === 4 ? "g:check" : "go-next"; size: 15; tint: Theme.textOnAccent; anchors.verticalCenter: parent.verticalCenter }
                SText { text: win.pageIdx === 2 ? qsTr("설정 적용") : win.pageIdx === 4 ? qsTr("완료") : qsTr("계속"); color: Theme.textOnAccent; font.pixelSize: 14; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter } }
            MouseArea { id: pma; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, pma); anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onClicked: { if (win.pageIdx === 1) win.pageIdx = 2; else if (win.pageIdx === 2) win.start(); else if (win.pageIdx === 4) Qt.quit() } }
        }
    }
    // page 4: Store / Settings (where the skip link is on the other pages)
    Row {
        visible: win.pageIdx === 4
        anchors.left: parent.left; anchors.bottom: parent.bottom; anchors.margins: 32
        spacing: 10
        SButton { text: qsTr("딜레이스토어 열기"); icon: "g:bag"; implicitHeight: 36; onClicked: sys.detach(["delay-store"]) }
        SButton { text: qsTr("설정 열기"); icon: "configure"; implicitHeight: 36; onClicked: sys.detach(["delay-settings"]) }
    }
    // skip
    SText {
        visible: win.pageIdx <= 2
        anchors.left: parent.left; anchors.bottom: parent.bottom; anchors.margins: 32
        text: qsTr("건너뛰기"); role: "sub"; font.pixelSize: 13
        MouseArea { id: skipMa; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, skipMa); anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: { sys.kwrite("delayosrc", "Welcome", "Done", "true"); win.skipped = true; win.pageIdx = 4 } }
    }
}
