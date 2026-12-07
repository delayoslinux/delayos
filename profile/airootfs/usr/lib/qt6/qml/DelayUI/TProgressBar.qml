// 하는 일: 얇은 진행 막대예요.
// 부르는 곳: `import DelayUI` 로 써요. 파일 앱(apps/files/qml/Main.qml).
import QtQuick
import QtQuick.Templates as T
import DelayUI

// Thin accent progress line (2–4 px). `thickness` sets the height; indeterminate slides a segment.
T.ProgressBar {
    id: c
    property int thickness: 4
    property color trackColor: Theme.sliderTrack
    implicitWidth: 120
    implicitHeight: thickness

    background: Rectangle { radius: c.thickness / 2; color: c.trackColor }
    contentItem: Item {
        clip: true
        Rectangle {
            visible: !c.indeterminate
            width: c.visualPosition * parent.width
            height: parent.height
            radius: c.thickness / 2
            color: Theme.accent
            Behavior on width { NumberAnimation { duration: Theme.ms(150) } }
        }
        Rectangle {
            id: seg
            visible: c.indeterminate
            width: parent.width * 0.3
            height: parent.height
            radius: c.thickness / 2
            color: Theme.accent
            NumberAnimation on x {
                running: c.indeterminate && c.visible
                loops: Animation.Infinite
                from: -seg.width; to: c.width
                duration: 1200
                easing.type: Easing.InOutQuad
            }
        }
    }
}
