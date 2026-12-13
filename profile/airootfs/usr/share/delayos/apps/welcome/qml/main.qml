// 하는 일: "앱 지원" 창이에요 — 이 PC에서 실행할 앱 종류(Windows·Android·Linux·Mac)를 골라요. 고른 것은 설치하고, 고르지 않은 것은 지워요.
// 부르는 곳: /usr/bin/delay-welcome (첫 로그인 때 delay-welcome-session 이 --autostart 로, 그 뒤로는 시작 메뉴의 "앱 지원").
import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import DelayUI
import DelaySys

// App support (2026-12-09, replaces the browser / app-support wizard; LiuBang: one edition, the person picks what
// the system supports after the first sign-in, no apps offered here, the window stays in the Start menu).
// Pages: 0 소개 (first start only) → 1 고르기 → 2 적용 중 → 3 완료.
// What is chosen gets installed, what is not gets removed (syskit/pkgs.py SUPPORT_PKGS), the Store shows only the
// chosen sections and the Start menu only the chosen apps (pkgs.set_support, [AppChoice] in delayosrc).
Window {
    id: win
    // 128 px less than the screen: the floating dock and system group (split/dock layouts, "windows go below")
    // reserve no space, and at 125/150 % a window 40 px short of the screen put the 적용 button under them
    // (the choices scroll since 12-12, so a short window still shows all of them)
    width: Math.min(1035, Screen.desktopAvailableWidth - 40)
    height: Math.min(714, Screen.desktopAvailableHeight - 128)
    minimumWidth: Math.min(760, Screen.desktopAvailableWidth - 40)
    minimumHeight: Math.min(560, Screen.desktopAvailableHeight - 128)
    visible: true
    title: qsTr("앱 지원")
    color: Theme.dark ? "#1C1C1F" : "#F3F3F5"

    // the first start shows the welcome page; opened again from the Start menu it goes straight to the choice
    property bool firstRun: sys.kread("delayosrc", "Welcome", "Done") !== "true"
    property int pageIdx: firstRun ? 0 : 1
    property bool online: true      // pkgs.online(): installing needs a network, removing does not
    property var sup: null          // pkgs.support(): per kind {chosen, asked, installed, present}
    property var want: ({ Windows: true, Android: false, Linux: true, Mac: false })
    property var steps: []          // [{label, key, kind: install|remove|apply, pkgs, state: wait|run|ok|fail}]
    property int stepIdx: -1
    property real stepFrac: 0
    property bool anyFail: false

    readonly property var kinds: [
        { key: "Windows", title: qsTr("Windows 앱"), icon: "window-duplicate", color: "#24A77A",
          desc: qsTr("Windows 프로그램(.exe, .msi)과 게임을 두 번 클릭해서 실행합니다. 딜레이엔진(Wine)을 사용합니다.") },
        { key: "Android", title: qsTr("Android 앱"), icon: "g:apk", color: "#3DDC84",
          desc: qsTr("Android 앱과 .apk 파일을 각각의 창에서 실행합니다. 처음 열 때 Android를 내려받습니다(약 1 GB).") },
        { key: "Linux", title: qsTr("Linux 앱"), icon: "g:terminal", color: "#E9A23B",
          desc: qsTr("Debian, Ubuntu, Fedora용 앱과 .deb, .rpm 파일을 설치합니다. 배포판마다 처음 쓸 때 한 번 내려받습니다.") },
        { key: "Mac", title: qsTr("Mac 앱"), icon: "g:mac", color: "#8E8E93",
          desc: qsTr("Mac 앱 이름으로 찾으면 DelayOS에서 대신 쓸 수 있는 앱을 알려 줍니다. 설치되는 것은 없습니다.") }
    ]

    function call(name, args, cb) { sys.call(name, args || [], function(s) { var r = null; try { r = JSON.parse(s) } catch (e) {} if (cb) cb(r) }) }
    function setWant(k, on) { var w = Object.assign({}, want); w[k] = on; want = w }
    Component.onCompleted: {
        var _ac = sys.accent(); if (_ac) Theme.accent = _ac; Theme.dark = sys.dark()
        call("pkgs.online", [], function(r) { win.online = r !== false })
        call("pkgs.support", [], function(r) {
            if (!r || !r.Windows) return
            win.sup = r
            // a choice made before is shown as it was; the first time: what this installation already has
            // (Windows and Linux apps come with the system, Android is installed when chosen)
            var w = {}
            for (var i = 0; i < win.kinds.length; i++) {
                var k = win.kinds[i].key, s = r[k]
                w[k] = s.asked ? s.chosen : (k === "Mac" ? false : s.present)
            }
            win.want = w
        })
    }

    function pkgsOf(k) { return { Windows: ["wine-staging", "wine-mono", "wine-gecko", "winetricks"], Android: ["waydroid"],
                                  Linux: ["distrobox", "podman", "fuse-overlayfs"] }[k] || [] }
    function start() {
        var add = [], drop = [], names = [], gone = []
        for (var i = 0; i < kinds.length; i++) {
            var k = kinds[i].key, s = sup ? sup[k] : null
            if (!s) continue
            if (want[k] && !s.present && pkgsOf(k).length) { add = add.concat(pkgsOf(k)); names.push(kinds[i].title) }
            if (!want[k] && s.installed.length) { drop = drop.concat(s.installed); gone.push(kinds[i].title) }
        }
        var st = []
        if (add.length) st.push({ label: qsTr("%1 지원 설치").arg(names.join(", ")), key: "sup-add", kind: "install", pkgs: add.join(" "), state: online ? "wait" : "skip" })
        if (drop.length) st.push({ label: qsTr("%1 지원 제거").arg(gone.join(", ")), key: "sup-drop", kind: "remove", pkgs: drop.join(" "), state: "wait" })
        st.push({ label: qsTr("스토어와 시작 메뉴에 반영"), key: "sup-apply", kind: "apply", state: "wait" })
        steps = st
        anyFail = false
        pageIdx = 2
        runStep(0)
    }
    // 배열을 새로 만들어 넣어야 화면이 바뀐 걸 알아채요(안의 값만 고치면 화면은 그대로예요)
    function setState(i, st) { var s = steps.slice(); s[i] = Object.assign({}, s[i], { state: st }); steps = s; if (st === "fail" || st === "skip") anyFail = true }
    function runStep(i) {
        stepIdx = i; stepFrac = 0
        if (i >= steps.length) { finish(); return }
        var st = steps[i]
        if (st.state === "skip") { setState(i, "skip"); runStep(i + 1); return }     // no network: nothing to download
        setState(i, "run")
        if (st.kind === "apply") {
            // what really is on the system now: a support whose install failed is not shown as chosen
            call("pkgs.support", [], function(r) {
                var c = {}
                for (var j = 0; j < win.kinds.length; j++) {
                    var k = win.kinds[j].key
                    c[k] = win.want[k] && (!r || !r[k] || k === "Mac" || r[k].present)
                }
                win.call("pkgs.set_support", [c], function() { win.setState(i, "ok"); win.runStep(i + 1) })
            })
            return
        }
        if (st.kind === "install") installer.install(st.key, "repo", st.pkgs)
        else installer.remove(st.key, "repo", st.pkgs)
    }
    function finish() {
        // 이 값(Welcome/Done)이 true 면 다음 로그인부터 창이 저절로 뜨지 않아요(delay-welcome --autostart 가 확인해요)
        sys.kwrite("delayosrc", "Welcome", "Done", "true")
        pageIdx = 3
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

    // ---- pages ------------------------------------------------------------------------
    Item {
        id: body
        width: 680
        // next / previous page: the new page is there in the first frame and settles in from the side it
        // comes from (opacity + translation of the page area)
        transform: Translate { id: bodyShift; x: 0 }
        property int lastIdx: win.pageIdx
        Connections {
            target: win
            function onPageIdxChanged() {
                if (Theme.motion > 0) {
                    bodyIn.stop(); bodyIn.dir = win.pageIdx >= body.lastIdx ? 1 : -1
                    body.opacity = 0.3; bodyShift.x = 24 * bodyIn.dir
                    // 주의(성능): 움직임은 다음 프레임부터 시작해요. 여기서 바로 시작하면 새 페이지의 첫 프레임이 늦어요
                    Theme.startAfterFrame(body, bodyIn)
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
        anchors.topMargin: 56; anchors.bottomMargin: 96

        // 0: intro (first start only)
        ColumnLayout {
            visible: win.pageIdx === 0
            anchors.centerIn: parent
            width: parent.width
            spacing: 14
            Image { Layout.alignment: Qt.AlignHCenter; source: "file:///usr/share/delayos/logo/delayos.svg"; sourceSize: Qt.size(168, 168); Layout.preferredWidth: 84; Layout.preferredHeight: 84 }
            SText { Layout.alignment: Qt.AlignHCenter; text: qsTr("DelayOS에 오신 것을 환영합니다"); font.pixelSize: 28; font.weight: Font.DemiBold }
            SText { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; role: "sub"; font.pixelSize: 14; lineHeight: 1.3
                text: qsTr("이 PC에서 실행할 앱 종류를 고르세요. 고른 것만 설치되고 나머지는 지워져 시스템이 가벼워집니다. 나중에 시작 메뉴의 '앱 지원'에서 언제든 바꿀 수 있습니다.") }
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

        // 1: choose (several at once). Scrolls inside the page area: at 125/150 % or in a small window the cards
        // used to run on under the 적용 button and out of the window. (6 px each side keep focus rings and the
        // select pop unclipped.)
        Flickable {
            visible: win.pageIdx === 1
            x: -6; width: parent.width + 12; height: parent.height
            contentHeight: choose.implicitHeight + 12
            clip: true
            boundsBehavior: Flickable.StopAtBounds
        ColumnLayout {
            id: choose
            x: 6; y: 6
            width: parent.width - 12
            spacing: 10
            SText { Layout.alignment: Qt.AlignHCenter; text: qsTr("이 PC에서 어떤 앱을 실행할까요?"); font.pixelSize: 28; font.weight: Font.DemiBold }
            SText { Layout.alignment: Qt.AlignHCenter; Layout.maximumWidth: 600; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap; role: "sub"; font.pixelSize: 14
                text: win.online ? qsTr("여러 개를 고를 수 있습니다. 고르지 않은 것은 시스템에서 지워집니다.")
                                 : qsTr("인터넷에 연결되어 있지 않습니다. 지우는 것은 지금 할 수 있고, 새로 설치하는 것은 연결된 뒤에 다시 고르세요.") }
            Item { height: 4; width: 1 }
            Repeater {
                model: win.kinds
                Rectangle {
                    id: acard
                    Layout.fillWidth: true; Layout.preferredHeight: 92; radius: Theme.rMd
                    readonly property bool sel: !!win.want[modelData.key]
                    readonly property bool has: !!(win.sup && win.sup[modelData.key] && (modelData.key === "Mac" || win.sup[modelData.key].present))
                    onSelChanged: if (sel && Theme.motion > 0) apop.restart()
                    NumberAnimation { id: apop; target: acard; property: "scale"; from: 0.985; to: 1; duration: Theme.fastMs; easing.type: Easing.OutCubic }
                    color: ama.containsMouse && !sel ? Theme.cardHover : Theme.card
                    border.width: sel ? 1.5 : 0; border.color: Theme.accent
                    RowLayout {
                        anchors.fill: parent; anchors.leftMargin: 20; anchors.rightMargin: 20; spacing: 16
                        SCheck { checked: acard.sel; onToggled: (on) => win.setWant(modelData.key, on) }
                        STile { icon: modelData.icon; glyph: modelData.color; size: 40 }
                        ColumnLayout { spacing: 4; Layout.fillWidth: true
                            Row { spacing: 8
                                SText { text: modelData.title; font.pixelSize: 15; font.weight: Font.DemiBold }
                                Rectangle { visible: acard.has && modelData.key !== "Mac"; height: 20; width: it.implicitWidth + 14; radius: 10; color: Theme.accentSoft; anchors.verticalCenter: parent.verticalCenter
                                    SText { id: it; anchors.centerIn: parent; text: qsTr("설치됨"); color: Theme.accent; font.pixelSize: 11 } } }
                            SText { text: modelData.desc; role: "sub"; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true; lineHeight: 1.15 } }
                    }
                    MouseArea { id: ama; anchors.fill: parent; z: -1; hoverEnabled: true; onClicked: win.setWant(modelData.key, !acard.sel) }
                }
            }
        }
        }

        // 2: applying
        ColumnLayout {
            visible: win.pageIdx === 2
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
            SText { Layout.alignment: Qt.AlignHCenter; text: qsTr("앱 지원을 바꾸고 있습니다"); font.pixelSize: 18; font.weight: Font.DemiBold }
            ColumnLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: 10
                Repeater {
                    model: win.steps
                    Row {
                        spacing: 10
                        Rectangle { width: 22; height: 22; radius: 11; anchors.verticalCenter: parent.verticalCenter
                            color: modelData.state === "ok" ? Theme.accentSoft : (modelData.state === "fail" || modelData.state === "skip") ? Qt.rgba(0.9,0.3,0.3,0.2) : "transparent"
                            border.width: modelData.state === "wait" ? 1.5 : 0; border.color: "#505056"
                            SSpinner { anchors.centerIn: parent; size: 18; visible: modelData.state === "run"; running: visible }
                            SIcon { anchors.centerIn: parent; size: 12; visible: modelData.state === "ok" || modelData.state === "fail" || modelData.state === "skip"
                                name: modelData.state === "ok" ? "g:check" : "g:cross"; tint: modelData.state === "ok" ? Theme.accent : "#E5484D" } }
                        SText { anchors.verticalCenter: parent.verticalCenter; font.pixelSize: 14
                            text: modelData.label + (modelData.state === "fail" ? qsTr(" — 하지 못했습니다") : modelData.state === "skip" ? qsTr(" — 인터넷 연결이 필요합니다") : "")
                            color: modelData.state === "wait" ? Theme.text3 : Theme.text1 }
                    }
                }
            }
        }

        // 3: done
        ColumnLayout {
            visible: win.pageIdx === 3
            anchors.centerIn: parent
            width: parent.width
            spacing: 14
            Rectangle { Layout.alignment: Qt.AlignHCenter; width: 72; height: 72; radius: 36; color: win.anyFail ? Qt.rgba(0.9,0.3,0.3,0.18) : Theme.accentSoft
                SIcon { anchors.centerIn: parent; size: 30; name: win.anyFail ? "g:cross" : "g:check"; tint: win.anyFail ? "#E5484D" : Theme.accent } }
            SText { Layout.alignment: Qt.AlignHCenter; text: win.anyFail ? qsTr("일부를 바꾸지 못했습니다") : qsTr("모두 준비되었습니다"); font.pixelSize: 26; font.weight: Font.DemiBold }
            SText { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; role: "sub"; font.pixelSize: 14; lineHeight: 1.3
                text: win.anyFail ? qsTr("인터넷 연결을 확인한 뒤 시작 메뉴의 '앱 지원'에서 다시 시도하세요.")
                                  : qsTr("앱은 딜레이스토어에서 설치하세요. 앱 지원은 시작 메뉴의 '앱 지원'에서 언제든 바꿀 수 있습니다.") }
        }
    }

    // ---- bottom buttons (32 px from the edges) ----------------------------------------------
    Row {
        id: navRow
        anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 32
        spacing: 10
        visible: win.pageIdx === 1 || win.pageIdx === 3
        Rectangle {
            visible: win.pageIdx === 1 && win.firstRun
            width: 96; height: 40; radius: Theme.rSm; color: bkma.containsMouse ? Qt.rgba(1,1,1,0.1) : Qt.rgba(1,1,1,0.06)
            SText { anchors.centerIn: parent; text: qsTr("뒤로"); font.pixelSize: 14 }
            MouseArea { id: bkma; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, bkma); anchors.fill: parent; hoverEnabled: true; onClicked: win.pageIdx = 0 }
        }
        Rectangle {
            width: pr.implicitWidth + 36; height: 40; radius: Theme.rSm
            readonly property bool ready: win.pageIdx !== 1 || win.sup !== null
            opacity: ready ? 1 : 0.5
            color: pma.containsMouse ? Qt.lighter(Theme.accent, 1.06) : Theme.accent
            Row { id: pr; anchors.centerIn: parent; spacing: 8
                SIcon { name: win.pageIdx === 3 ? "g:check" : "go-next"; size: 15; tint: Theme.textOnAccent; anchors.verticalCenter: parent.verticalCenter }
                SText { text: win.pageIdx === 1 ? qsTr("적용") : qsTr("완료"); color: Theme.textOnAccent; font.pixelSize: 14; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter } }
            MouseArea { id: pma; enabled: parent.ready; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, pma); anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onClicked: { if (win.pageIdx === 1) win.start(); else Qt.quit() } }
        }
    }
    // page 3: the Store (apps are installed there, not in this window)
    Row {
        visible: win.pageIdx === 3
        anchors.left: parent.left; anchors.bottom: parent.bottom; anchors.margins: 32
        spacing: 10
        SButton { text: qsTr("딜레이스토어 열기"); icon: "g:bag"; implicitHeight: 36; onClicked: sys.detach(["delay-store"]) }
    }
    // skip (first start): nothing changes, the window does not come back by itself
    SText {
        visible: win.pageIdx <= 1 && win.firstRun
        anchors.left: parent.left; anchors.bottom: parent.bottom; anchors.margins: 32
        text: qsTr("나중에"); role: "sub"; font.pixelSize: 13
        MouseArea { id: skipMa; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, skipMa); anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: { sys.kwrite("delayosrc", "Welcome", "Done", "true"); Qt.quit() } }
    }
}
