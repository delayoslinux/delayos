// 하는 일: 가로 슬라이더예요.
// 부르는 곳: 부르는 곳을 찾지 못함 (DelayUI/qmldir 에 등록만 되어 있어요).
import QtQuick
import QtQuick.Templates as T
import DelayUI

// Horizontal slider (§8.1): 150 px track, 3 px #5A5A60, accent fill, 12 px accent knob with a 2 px darker ring.
T.Slider {
    id: c
    implicitWidth: 150
    implicitHeight: 24
    padding: 6
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    opacity: enabled ? 1 : 0.4

    background: Item {
        x: c.leftPadding
        y: c.topPadding + Math.round((c.availableHeight - height) / 2)
        width: c.availableWidth
        height: 3
        Rectangle { anchors.fill: parent; radius: 1.5; color: Theme.sliderTrack }
        Rectangle {
            width: c.visualPosition * parent.width
            height: parent.height
            radius: 1.5
            color: Theme.accent
        }
    }

    handle: Rectangle {
        x: c.leftPadding + c.visualPosition * (c.availableWidth - width)
        y: c.topPadding + Math.round((c.availableHeight - height) / 2)
        width: c.pressed || c.hovered ? 14 : 12
        height: width
        radius: width / 2
        color: Theme.accent
        border.width: 2
        border.color: Qt.darker(Theme.accent, 1.6)
        Behavior on width { NumberAnimation { duration: Theme.ms(90) } }
        // value bubble while dragging (opacity / scale from the knob); `valueText` overrides the text
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            y: -height - 6
            width: Math.max(34, bubbleText.implicitWidth + 14)
            height: 22
            radius: height / 2
            color: Theme.dark ? "#E4E4E8" : "#2D2D31"
            opacity: c.pressed ? 1 : 0
            scale: c.pressed ? 1 : 0.8
            transformOrigin: Item.Bottom
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Theme.fastMs; easing.type: Easing.OutCubic } }
            Behavior on scale { NumberAnimation { duration: Theme.fastMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeSpring } }
            Text {
                id: bubbleText
                anchors.centerIn: parent
                text: c.valueText !== "" ? c.valueText
                    : (Math.abs(c.to - c.from) >= 10 ? String(Math.round(c.value)) : Math.round(c.position * 100) + "%")
                font.family: Theme.font
                font.pixelSize: Theme.fsSmall
                font.weight: Font.DemiBold
                color: Theme.dark ? "#14161C" : "#F7F7F8"
            }
        }
    }
    property string valueText: ""
}
