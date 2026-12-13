// 하는 일: DelayOS 앱의 맨 바깥 창이에요 (배경색, 글꼴, 가운데 배치, 공용 토스트).
// 부르는 곳: `import DelayUI` 로 써요. 계산기, 파일, 메모장, 캡처 도구, 작업 관리자의 Main.qml.
import QtQuick
import QtQuick.Window
import DelayUI

// Top-level app window: window-bg body, Inter font, centred on first show.
// The title bar itself is the KWin DelayOS decoration (§9.1); set `title` ("제목 없음 - 메모장").
// Use `toast` for the shared in-window toast (bottom-centre): win.toast.show("…").
Window {
    id: win
    property alias toast: toastItem
    default property alias content: body.data

    color: Theme.windowBg
    visible: true

    Component.onCompleted: {
        if (screen) {
            x = Math.max(0, Math.round((screen.width - width) / 2))
            y = Math.max(0, Math.round((screen.height - height) / 2))
        }
    }

    Item {
        id: body
        anchors.fill: parent
    }

    TToast {
        id: toastItem
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 28
    }
}
