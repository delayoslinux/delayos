import QtQuick
import QtQuick.Window
import DelayUI

// 딜레이스토어 (Delay Store): the window around StoreView.qml, which holds the whole Store (title area with the
// search, the navigation rail, the pages). Delay Hub shows the same StoreView in its 앱 tab.
Window {
    id: shell
    width: Math.min(1200, Screen.desktopAvailableWidth - 40)
    height: Math.min(820, Screen.desktopAvailableHeight - 40)
    minimumWidth: 820; minimumHeight: 560
    visible: true
    title: qsTr("딜레이스토어")
    color: Theme.windowBg

    StoreView { id: sv; anchors.fill: parent; startArgs: appArgs }

    // a second launch (delay-store --installed, an appstream:// link ...): the arguments come here
    Connections {
        target: sys
        function onActivated(a) { sv.closeWhenIdle = false; shell.visible = true; sv.handleArgs(a); shell.raise(); shell.requestActivate() }
    }
    // Closing the window while something installs ended the Store and with it the job: the view asks first
    // (창 닫기 only hides the window; the Store quits by itself after the last job)
    onClosing: (close) => {
        if (!sv.busyNow()) return
        close.accepted = false
        sv.askQuit()
    }
}
