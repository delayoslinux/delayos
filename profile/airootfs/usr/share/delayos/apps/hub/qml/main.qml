import QtQuick
import QtQuick.Window
import DelayUI
import DelaySys
import "../../store/qml" as Store

// Delay Hub (org.delayos.Hub): 홈 (this PC: picture with live sensors, checks, power / game mode, clean-up),
// 앱 (the Delay Store itself: store/qml/StoreView.qml, embedded) and 기기 (mice, keyboards, headsets).
// Each page is built at its first visit and kept; the 앱 page (the Store backend) costs nothing until it is opened.
// Live values are asked for only while 홈 is shown in a visible window (hubback.live every 2 s).
Window {
    id: hub
    width: Math.min(1320, Screen.desktopAvailableWidth - 40)
    height: Math.min(880, Screen.desktopAvailableHeight - 40)
    minimumWidth: 900; minimumHeight: 600
    visible: true
    title: qsTr("Delay Hub")
    color: Theme.windowBg

    property string page: "home"
    readonly property bool shown: visible && visibility !== Window.Minimized && visibility !== Window.Hidden
    property var ov: null                 // hubback.overview (static, once)

    function call(name, args, cb) {
        sys.call(name, args || [], function(s) {
            var r = null
            try { r = JSON.parse(s) } catch (e) {}
            if (r && r.error) console.warn("[hub]", name, r.error)
            if (cb) cb(r)
        })
    }
    function fmtBytes(b) {
        if (b === undefined || b === null || b < 0) return "-"
        if (b >= 1e12) return (b / 1e12).toFixed(b >= 1e13 ? 0 : 1) + " TB"
        if (b >= 1073741824) return (b / 1073741824).toFixed(1) + " GB"
        return Math.max(0, Math.round(b / 1048576)) + " MB"
    }
    function fmtNum(n) { return Number(n).toLocaleString(Qt.locale(), "f", 0) }
    function handleArgs(a) {
        if (!a || !a.length) return
        if (a[0] === "--apps" || a[0] === "--store") { page = "apps"; if (a.length > 1 && appsL.item) appsL.item.handleArgs(a.slice(1)); else appsL.pendingArgs = a.slice(1) }
        else if (a[0] === "--devices") page = "devices"
        else if (a[0] === "--home") page = "home"
    }
    Component.onCompleted: {
        var _ac = sys.accent(); if (_ac) Theme.accent = _ac; Theme.dark = sys.dark()
        call("hubback.overview", [], function(r) { if (r && !r.error) hub.ov = r })
        handleArgs(appArgs)
    }
    Connections {
        target: sys
        function onAccentChanged(a) { if (a) Theme.accent = a }
        function onDarkChanged(d) { Theme.dark = d }
        function onActivated(a) { if (appsL.item) appsL.item.closeWhenIdle = false; hub.visible = true; hub.handleArgs(a); hub.raise(); hub.requestActivate() }
    }
    // the Store asks before the window closes while an app installs (the job runs on; the Hub quits after it)
    onClosing: (close) => {
        if (!appsL.item || !appsL.item.busyNow()) return
        close.accepted = false
        hub.page = "apps"
        appsL.item.askQuit()
    }

    // ---- navigation rail: the DelayOS mark, then 홈 / 앱 / 기기 -------------------------------------
    readonly property var rail: [
        { id: "home", label: qsTr("홈"), icon: "go-home" },
        { id: "apps", label: qsTr("앱"), icon: "view-app-grid-symbolic" },
        { id: "devices", label: qsTr("기기"), icon: "input-mouse" }
    ]
    Column {
        id: railCol
        x: 4; y: 12; width: 80
        spacing: 2
        Item {
            width: 80; height: 58
            Rectangle {
                anchors.centerIn: parent; width: 38; height: 38; radius: 11
                gradient: Gradient { orientation: Gradient.Vertical
                    GradientStop { position: 0; color: Qt.lighter(Theme.accent, 1.15) } GradientStop { position: 1; color: Qt.darker(Theme.accent, 1.4) } }
                Text { anchors.centerIn: parent; text: "D"; color: "white"; font.pixelSize: 19; font.weight: Font.Black; font.family: Theme.font }
            }
        }
        Repeater {
            model: hub.rail
            Item {
                id: ri
                readonly property bool sel: hub.page === modelData.id
                width: 80; height: 62
                Rectangle { anchors.fill: parent; anchors.margins: 3; radius: Theme.rMd
                    color: rma.pressed ? Theme.pressed : rma.containsMouse && !ri.sel ? Theme.hover : "transparent" }
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter; y: 9
                    width: 44; height: 28; radius: 14
                    color: ri.sel ? Theme.accent : "transparent"
                    Behavior on color { ColorAnimation { duration: Theme.fastMs } }
                    SIcon { anchors.centerIn: parent; name: modelData.icon; size: 16; tint: ri.sel ? Theme.textOnAccent : Theme.text2 }
                }
                SText {
                    anchors.horizontalCenter: parent.horizontalCenter; y: 40; width: 76
                    horizontalAlignment: Text.AlignHCenter
                    text: modelData.label; font.pixelSize: 11
                    color: ri.sel ? Theme.text1 : Theme.text2; font.weight: ri.sel ? Font.DemiBold : Font.Normal
                }
                MouseArea { id: rma; anchors.fill: parent; hoverEnabled: true; onClicked: hub.page = modelData.id }
                activeFocusOnTab: true
                onActiveFocusChanged: Theme.focusRing(ri, activeFocus)
                Keys.onPressed: (e) => {
                    if (Theme.isActivate(e)) hub.page = modelData.id
                    else if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) Theme.focusStep(ri, e.key === Qt.Key_Down)
                    else return
                    e.accepted = true
                }
            }
        }
    }

    // ---- pages --------------------------------------------------------------------------------------------
    // 홈 and 기기 sit on the page layer (Mica look, rounded top-left corner); the Store draws its own layer.
    Rectangle {
        id: layer
        visible: hub.page !== "apps"
        x: 88; y: 10
        width: parent.width - x + radius; height: parent.height - y + radius
        radius: Theme.rLg
        color: Theme.dark ? Qt.rgba(1, 1, 1, 0.03) : Qt.rgba(1, 1, 1, 0.62)
        border.width: 1; border.color: Theme.rim
    }
    Loader {
        id: homeL
        x: 88; y: 10; width: parent.width - x; height: parent.height - y
        visible: hub.page === "home"
        active: false
        source: "HomePage.qml"
        onVisibleChanged: if (visible) active = true
        Component.onCompleted: if (visible) active = true
        TPageIn { target: homeL }
    }
    Loader {
        id: appsL
        property var pendingArgs: []
        x: 88; y: 0; width: parent.width - x; height: parent.height
        visible: hub.page === "apps"
        active: false
        sourceComponent: Component { Store.StoreView { embedded: true; startArgs: appsL.pendingArgs } }
        onVisibleChanged: if (visible) active = true
        Component.onCompleted: if (visible) active = true
        TPageIn { target: appsL }
    }
    Loader {
        id: devL
        x: 88; y: 10; width: parent.width - x; height: parent.height - y
        visible: hub.page === "devices"
        active: false
        source: "DevicesPage.qml"
        onVisibleChanged: if (visible) active = true
        Component.onCompleted: if (visible) active = true
        TPageIn { target: devL }
    }
    SToast { id: toast; bottomMargin: 18 }
}
