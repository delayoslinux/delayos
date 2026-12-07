// 하는 일: 작은 어두운 말풍선(툴팁)이에요.
// 부르는 곳: DelayUI/TIconButton.qml 만 써요.
import QtQuick
import QtQuick.Templates as T
import DelayUI

// Small dark tooltip (12 px), 600 ms delay.
T.ToolTip {
    id: c
    delay: 600
    timeout: 6000
    x: parent ? Math.round((parent.width - implicitWidth) / 2) : 0
    y: parent ? parent.height + 6 : 0
    padding: 6
    leftPadding: 9
    rightPadding: 9
    implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent | T.Popup.CloseOnReleaseOutsideParent

    contentItem: Text {
        text: c.text
        font.family: Theme.font
        font.pixelSize: Theme.fsSmall
        color: Theme.text1
    }
    background: Rectangle {
        color: Theme.popupBg
        radius: Theme.rSm
        border.width: 1
        border.color: Theme.popupRim
    }
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.ms(100) } }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Theme.ms(80) } }
}
