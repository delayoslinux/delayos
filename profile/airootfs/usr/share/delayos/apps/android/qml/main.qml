// 하는 일: 'Android 앱' 창. Android 설정, F-Droid·.apk 설치, 설치된 앱 목록과 실행/제거를 보여 줘요.
// 부르는 곳: /usr/bin/delay-android-apps 가 syskit.run_app 으로 이 파일을 열어요.
import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import QtQuick.Controls.Basic as C
import QtQuick.Dialogs
import DelayUI
import DelaySys

// Android 앱: set up Android (no Google apps), F-Droid, install .apk files, launch apps in their own windows. Android runs only while an app window is open.
Window {
    id: win
    width: 900; height: Math.min(640, Screen.desktopAvailableHeight - 40)
    minimumWidth: 640; minimumHeight: 460
    visible: true
    title: qsTr("Android 앱")
    color: Theme.windowBg

    property var st: ({ installed: true, initialized: true, running: false })
    property var apps: []
    property bool loading: true
    property string job: ""
    property string line: ""
    property real frac: -1
    property string launching: ""
    property bool appsIn: false        // true while the first app list is being built (tiles cascade in)

    function call(name, args, cb) { sys.call(name, args || [], function(s) { var r = null; try { r = JSON.parse(s) } catch (e) {} if (cb) cb(r) }) }
    function load() {
        loading = true
        call("androidback.status", [], function(r) {
            if (r) win.st = r
            if (r && r.initialized) call("androidback.apps", [], function(a) {
                win.loading = false
                if (!Array.isArray(a)) return
                win.appsIn = win.apps.length === 0      // the first list rises in; a reload (same apps, built again) does not move
                // 주의(성능): 이걸 바꾸면 느려져요 — 같은 목록을 다시 넣으면 타일(아이콘·메뉴)을 전부 새로 만들어요
                // after every launch / stop / keep-running switch: an unchanged list keeps its tiles (a new
                // array destroyed and built every tile with its icon and menu again)
                if (JSON.stringify(a) !== JSON.stringify(win.apps))
                    win.apps = a
                win.appsIn = false
            })
            else win.loading = false
        })
    }
    // Android without Google apps (F-Droid is the store); the container is not started here: it starts with the first app
    // one job at a time: job/line/frac and the progress card belong to one spawned process (a second install
    // started meanwhile mixed its progress in, and the first one to end cleared the card)
    function busy() { if (job === "") return false; toast.show(qsTr("다른 작업이 진행 중이에요"), "g:cross"); return true }
    function setup() { if (busy()) return; job = "init"; line = qsTr("Android를 내려받는 중… (약 1 GB)"); frac = -1; sys.spawn("android-init", ["pkexec", "/usr/lib/delayos/delay-android-helper", "init"]) }
    function fdroid() { if (busy()) return; job = "fdroid"; line = qsTr("F-Droid를 준비하는 중…"); frac = -1; sys.spawn("android-fdroid", ["delay-android-app", "fdroid"]) }
    function installApk(p) { if (busy()) return; job = "apk"; line = qsTr("앱을 설치하는 중…"); frac = -1; sys.spawn("android-apk", ["delay-android-app", "install", p]) }
    function ours(id) { return id === "android-init" || id === "android-pkg" || id === "android-fdroid" || id === "android-apk" }
    function installWaydroid() { if (busy()) return; job = "pkg"; line = qsTr("설치를 준비하는 중…"); sys.spawn("android-pkg", ["pkexec", sys.helper(), "install", "waydroid"]) }
    Component.onCompleted: { var _ac = sys.accent(); if (_ac) Theme.accent = _ac; Theme.dark = sys.dark(); load() }
    Connections {
        target: sys
        // a second launch (start menu, or delay-android-app when Android is not ready): bring this window up
        function onActivated(args) { win.show(); win.raise(); win.requestActivate(); sys.raiseWindow(); win.load() }
        function onProcLine(id, l) {
            if (!win.ours(id)) return
            // '@@ 퍼센트 글자' 줄은 delay-android-app이 보내는 진행 상황이에요. 그 밖의 줄은 waydroid·pacman이 찍는 글자예요.
            var a = l.match(/^@@ (\d+) (.*)$/)                 // delay-android-app: "@@ percent text"
            if (a) { win.frac = Math.min(1, parseInt(a[1]) / 100); win.line = a[2]; return }
            win.line = l
            var mb = l.match(/(\d+(?:\.\d+)?) MB\/(\d+(?:\.\d+)?) MB/)      // waydroid init: "100.66 MB/847.45 MB"
            if (mb) { win.frac = Math.min(1, parseFloat(mb[1]) / parseFloat(mb[2])); return }
            var m = l.match(/(\d{1,3}(?:\.\d+)?)\s*%/)
            if (m) win.frac = Math.min(1, parseFloat(m[1]) / 100)
        }
        function onProcDone(id, code) {
            if (!win.ours(id)) return
            win.job = ""
            if (id === "android-init" && code === 0) win.call("androidback.post_init", [])
            toast.show(code === 0 ? (id === "android-init" ? qsTr("Android 설정을 마쳤습니다") : id === "android-pkg" ? qsTr("설치했습니다") : qsTr("설치했습니다. 시작 메뉴에도 표시됩니다."))
                       : (id === "android-init" && code === 28 ? qsTr("저장 공간이 부족합니다. Android에는 약 1.5 GB가 필요합니다.") : qsTr("완료하지 못했습니다")),
                       code === 0 ? "g:check" : "g:cross")
            win.load()
        }
    }

    FileDialog {
        id: apkDlg
        title: qsTr("Android 앱 선택")
        nameFilters: [qsTr("Android 앱 (*.apk)")]
        onAccepted: win.installApk(decodeURIComponent(selectedFile.toString().replace("file://", "")))
    }

    Flickable {
        anchors.fill: parent
        contentHeight: col.implicitHeight + 48
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        C.ScrollBar.vertical: C.ScrollBar { contentItem: Rectangle { implicitWidth: 4; radius: 2; color: Qt.rgba(0.5,0.5,0.5,0.4) } }
        ColumnLayout {
            id: col
            x: 32; y: 24; width: parent.width - 64
            spacing: 6
            RowLayout {
                spacing: 16; Layout.fillWidth: true; Layout.bottomMargin: 10
                Rectangle {
                    width: 52; height: 52; radius: 12
                    gradient: Gradient { GradientStop { position: 0; color: "#3DCB83" } GradientStop { position: 1; color: "#1B8C4F" } }
                    border.width: 1; border.color: Qt.rgba(1,1,1,0.18)
                    Rectangle { anchors.centerIn: parent; width: 22; height: 34; radius: 5; color: "transparent"; border.width: 2; border.color: "#0F4D2B"
                        Grid { anchors.centerIn: parent; columns: 2; spacing: 2
                            Repeater { model: 6; Rectangle { width: 6; height: 6; radius: 1.5; color: "#B9F5D0" } } } }
                }
                ColumnLayout { spacing: 2; Layout.fillWidth: true
                    SText { text: qsTr("Android 앱"); role: "title" }
                    SText { text: qsTr("DelayOS에서 Android 앱 실행: F-Droid에서 앱을 받거나 .apk 파일을 설치하세요. 앱마다 별도 창으로 열립니다."); role: "sub"; font.pixelSize: 13; Layout.fillWidth: true; wrapMode: Text.Wrap } }
            }

            // setup card
            // 설치 안 됨 / 설정 전 / 설정 중 / 준비됨: each block that comes or goes with the state fades in (TPageIn,
            // opacity + scale of that block, Theme.pageMs)
            Rectangle {
                id: setupCard
                TPageIn { target: setupCard }
                visible: !win.st.installed || !win.st.initialized || win.job === "init"
                Layout.fillWidth: true; Layout.preferredHeight: setupCol.implicitHeight + 40; radius: 10; color: Theme.card
                ColumnLayout {
                    id: setupCol
                    x: 20; y: 20; width: parent.width - 40; spacing: 10
                    SText { text: !win.st.installed ? qsTr("Android 앱 지원이 설치되어 있지 않습니다") : qsTr("Android 설정"); font.pixelSize: 17; font.weight: Font.DemiBold }
                    SText { Layout.fillWidth: true; wrapMode: Text.Wrap; role: "sub"; font.pixelSize: 13
                        text: qsTr("Android를 한 번 내려받습니다(약 1 GB, Google 앱 없음). 그다음부터는 Android 앱이 각각 일반 창으로 열리고, 마지막 Android 창을 닫으면 Android도 꺼져 메모리를 쓰지 않습니다.") }
                    SProgress { id: setupProg; visible: win.job !== ""; Layout.fillWidth: true; value: Math.max(0, win.frac); indeterminate: win.frac < 0
                        TPageIn { target: setupProg; fromScale: 1 } }
                    SText { visible: win.job !== ""; text: win.line; role: "sub"; Layout.fillWidth: true; elide: Text.ElideRight }
                    SButton { visible: win.job === ""; kind: "accent"; implicitHeight: 34; text: !win.st.installed ? qsTr("설치") : qsTr("Android 설정")
                        onClicked: !win.st.installed ? win.installWaydroid() : win.setup() }
                }
            }

            // actions
            RowLayout {
                id: actionsRow
                TPageIn { target: actionsRow; fromScale: 1 }
                visible: win.st.initialized && win.job !== "init"
                Layout.fillWidth: true; spacing: 8
                SButton { kind: "accent"; icon: "g:bag"; text: win.st.fdroid ? "F-Droid" : qsTr("F-Droid 설치"); implicitHeight: 34; busy: win.job === "fdroid"; onClicked: win.st.fdroid ? (win.launching = "org.fdroid.fdroid", win.call("androidback.launch", ["org.fdroid.fdroid"], function() { win.launching = ""; win.load() })) : win.fdroid() }
                SButton { icon: "g:apk"; text: qsTr(".apk 설치"); implicitHeight: 34; busy: win.job === "apk"; onClicked: apkDlg.open() }
                SButton { icon: "g:monitor"; text: qsTr("전체 Android 화면"); implicitHeight: 34; onClicked: win.call("androidback.full_ui", []) }
                Item { Layout.fillWidth: true }
                SButton { icon: "g:gamepad"; text: qsTr("게임 컨트롤"); implicitHeight: 34; onClicked: sys.detach(["delay-settings", "keymapping"]) }
            }
            // progress of F-Droid / .apk installs (the setup card shows its own)
            ColumnLayout {
                id: jobBox
                TPageIn { target: jobBox; fromScale: 1 }
                visible: win.job === "apk" || win.job === "fdroid"
                Layout.fillWidth: true; spacing: 4
                SProgress { Layout.fillWidth: true; value: Math.max(0, win.frac); indeterminate: win.frac < 0 }
                SText { text: win.line; role: "sub"; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight }
            }
            // Android costs memory only while an Android window is open
            RowLayout {
                id: powerRow
                TPageIn { target: powerRow; fromScale: 1 }
                visible: win.st.initialized && win.job === ""
                Layout.fillWidth: true; spacing: 10
                SText {
                    id: powerText
                    // 꺼짐 ↔ 켜짐: the new sentence is there at once and settles in (opacity + 6 px, swapMs)
                    transform: Translate { id: powerShift; y: 0 }
                    onTextChanged: if (Theme.motion > 0) powerIn.restart()
                    ParallelAnimation {
                        id: powerIn
                        NumberAnimation { target: powerText; property: "opacity"; from: 0.35; to: 1; duration: Theme.swapMs; easing.type: Easing.OutCubic }
                        NumberAnimation { target: powerShift; property: "y"; from: 6; to: 0; duration: Theme.swapMs; easing.type: Easing.OutCubic }
                    }
                    Layout.fillWidth: true; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap
                    text: win.st.running ? qsTr("Android가 켜져 있습니다. 마지막 Android 창을 닫으면 자동으로 꺼집니다.") : qsTr("Android는 꺼져 있고 메모리를 쓰지 않습니다. 앱을 열면 자동으로 켜집니다.") }
                SButton { visible: win.st.running; implicitHeight: 28; text: qsTr("지금 끄기"); onClicked: win.call("androidback.stop", [], function() { win.load() }) }
                SToggle { checked: !!win.st.keepRunning; onToggled: function(on) { win.call("androidback.keep_running", [on], function() { win.load() }) } }
                SText { text: qsTr("창을 닫아도 계속 켜 두기"); role: "sub"; font.pixelSize: 12 }
            }
            SHeader { visible: win.st.initialized; text: qsTr("내 앱") + (win.apps.length ? " (" + win.apps.filter(function(a) { return !a.system }).length + ")" : "") }
            SText { id: noApps; TPageIn { target: noApps; fromScale: 1 }
                visible: win.st.initialized && !win.loading && win.apps.length === 0; role: "sub"; font.pixelSize: 13
                text: win.st.running ? qsTr("아직 설치한 앱이 없습니다. F-Droid에서 설치하거나 .apk 파일을 설치하세요.") : qsTr("Android가 꺼져 있습니다. 앱을 열면 자동으로 시작됩니다.") }
            SSpinner { visible: win.loading; size: 24; Layout.alignment: Qt.AlignHCenter }
            Flow {
                Layout.fillWidth: true
                spacing: 10
                Repeater {
                    model: win.apps
                    Rectangle {
                        id: tile
                        width: 128; height: 120; radius: 10
                        color: ama.containsMouse ? Theme.cardHover : Theme.card
                        opacity: modelData.system ? 0.75 : 1
                        // first list: the tiles rise in one after the other (opacity from 35 % + 8 px, staggerMs apart,
                        // at most 12 steps); every tile is drawn from the first frame on
                        transform: Translate { id: tileShift; y: 0 }
                        Component.onCompleted: if (win.appsIn && Theme.motion > 0) tileIn.start()
                        SequentialAnimation {
                            id: tileIn
                            PropertyAction { target: tile; property: "opacity"; value: 0.35 }
                            PropertyAction { target: tileShift; property: "y"; value: 8 }
                            PauseAnimation { duration: Math.min(index, 12) * Theme.staggerMs }
                            ParallelAnimation {
                                NumberAnimation { target: tile; property: "opacity"; to: modelData.system ? 0.75 : 1; duration: Theme.listMs; easing.type: Easing.OutCubic }
                                NumberAnimation { target: tileShift; property: "y"; to: 0; duration: Theme.listMs; easing.type: Easing.OutCubic }
                            }
                        }
                        SAppIcon { anchors.horizontalCenter: parent.horizontalCenter; y: 16; size: 48; source: modelData.icon; fallback: "android" }
                        SText { anchors.horizontalCenter: parent.horizontalCenter; y: 74; width: parent.width - 16; horizontalAlignment: Text.AlignHCenter; text: modelData.name; font.pixelSize: 12 }
                        SText { visible: modelData.layout; anchors.horizontalCenter: parent.horizontalCenter; y: 92; text: qsTr("게임 컨트롤"); color: Theme.accent; font.pixelSize: 10 }
                        // 주의(성능): 이걸 바꾸면 느려져요 — 스피너를 타일마다 미리 만들면 앱 수만큼 쓸데없이 만들어져요
                        Loader { active: win.launching === modelData.pkg; visible: active; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 8
                                 sourceComponent: SSpinner { size: 14 } }      // built only while this app starts
                        MouseArea {
                            id: ama; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, ama)
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: function(mouse) {
                                if (mouse && mouse.button === Qt.RightButton) { amenu.popup(); return }      // mouse is null from the keyboard
                                win.launching = modelData.pkg; win.call("androidback.launch", [modelData.pkg], function() { win.launching = ""; win.load() })
                            }
                        }
                        C.Menu {
                            id: amenu
                            C.MenuItem { text: qsTr("열기"); onTriggered: { win.launching = modelData.pkg; win.call("androidback.launch", [modelData.pkg], function() { win.launching = ""; win.load() }) } }
                            C.MenuItem { text: qsTr("제거"); enabled: !modelData.system
                                onTriggered: { win.launching = modelData.pkg; win.call("androidback.uninstall", [modelData.pkg], function(r) { win.launching = ""; toast.show(r && r.ok ? qsTr("제거했습니다") : qsTr("제거하지 못했습니다"), r && r.ok ? "g:check" : "g:cross"); win.load() }) } }
                        }
                    }
                }
            }
        }
    }
    SToast { id: toast }
}
