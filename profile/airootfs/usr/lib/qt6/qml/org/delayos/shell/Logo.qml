// 하는 일: DelayOS 로고를 그려요 (그림 파일이 없으면 강조색 동그라미).
// 부르는 곳: 독의 시작 단추(dock/main.qml), 상단 바의 로고 단추(topbar/main.qml).
import QtQuick
import DelayUI

// DelayOS logo mark (full colour) from the theme stream: /usr/share/delayos/logo/delayos.svg
// Falls back to an accent-coloured disc while the artwork is missing.
Item {
    id: root
    property real size: 16
    implicitWidth: size
    implicitHeight: size
    width: size
    height: size

    Image {
        id: img
        anchors.fill: parent
        source: "file:///usr/share/delayos/logo/delayos.svg"
        sourceSize: Qt.size(Math.ceil(root.size * 2), Math.ceil(root.size * 2))
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: true
        asynchronous: false
    }
    Rectangle {
        visible: img.status === Image.Error
        anchors.fill: parent
        radius: width / 2
        color: Theme.accent
    }
}
