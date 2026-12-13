// 하는 일: 파일을 끌어다 놓을 수 있는 자리 하나예요 (폴더 타일, 사이드바 항목, 탭, 주소 줄 조각, 열린 폴더).
// 부르는 곳: files/qml/Main.qml, FolderView.qml, Sidebar.qml. 실제 판단(이동/복사)은 ctl 로 받은 창(Main.qml)이 해요.
import QtQuick
import DelayUI

// Drop zone for files (text/uri-list): a folder tile or row, a sidebar place, a tab, an address segment,
// or the folder that is open. `ctl` is the window; it decides move / copy (Ctrl = copy, Shift = move,
// another drive = copy) and shows the hint next to the pointer.
//   DropTarget { anchors.fill: parent; ctl: win; target: "/home/me/문서"; springLoaded: true; onSprung: win.go(target) }
DropArea {
    id: da
    property string target: ""           // folder path, or the trash URL
    property var ctl: null
    property bool springLoaded: false    // hovering for a moment opens the target (emits sprung)
    property bool frame: true
    property real frameRadius: Theme.rSm
    property bool hot: false             // a drop here would be accepted
    signal sprung()

    keys: ["text/uri-list"]
    // 받을지 말지는 창(ctl.dragEnter)이 정해요. 못 받는 자리면 accepted 를 꺼서 아래에 깔린 다른 놓기 영역이 받게 해요
    onEntered: (d) => {
        hot = !!ctl && ctl.dragEnter(d, target, da)
        if (!hot) d.accepted = false
    }
    onPositionChanged: (d) => { if (hot) ctl.dragMove(d, target, da) }
    onExited: { hot = false; if (ctl) ctl.dragLeave(da) }
    onDropped: (d) => { hot = false; ctl.dropOn(d, target, da) }
    Component.onDestruction: if (hot && ctl) ctl.dragLeave(da)

    Rectangle {
        visible: da.hot && da.frame
        anchors.fill: parent
        radius: da.frameRadius
        color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.14)
        border.width: 1.5
        border.color: Theme.accent
    }
}
