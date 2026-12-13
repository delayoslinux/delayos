// 하는 일: 켬/끔 스위치예요.
// 부르는 곳: 부르는 곳을 찾지 못함 (DelayUI/qmldir 에 등록만 되어 있어요).
import QtQuick
import QtQuick.Templates as T
import DelayUI

// Toggle switch (§8.1): 40×20 track, 14 px knob. ON = accent track + white knob,
// OFF = transparent track with 1 px #A0A0A7 border and a text-2 knob.
// A 12 px "켬"/"끔" label sits to the left (showState: false hides it; `text` overrides it).
T.Switch {
    id: c
    property bool showState: true
    property string onText: Tr.t("켬")
    property string offText: Tr.t("끔")

    implicitWidth: (showState ? label.implicitWidth + 10 : 0) + 40
    implicitHeight: 24
    padding: 0
    spacing: 10
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    opacity: enabled ? 1 : 0.4

    indicator: Rectangle {
        x: c.width - width
        y: Math.round((c.height - height) / 2)
        width: 40
        height: 20
        radius: 10
        color: c.hovered ? Theme.hover : "transparent"
        border.width: 1
        border.color: c.visualFocus ? Theme.accent : Theme.toggleOffKnob
        // the accent fill fades in over the outlined track (opacity only); the thumb slides with a light spring
        Rectangle {
            anchors.fill: parent; radius: height / 2
            color: c.hovered ? Qt.lighter(Theme.accent, 1.06) : Theme.accent
            opacity: c.checked ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.toggleMs; easing.type: Easing.OutCubic } }
        }

        Rectangle {
            readonly property int w: c.pressed ? 17 : (c.hovered ? 15 : 14)
            width: w
            height: c.hovered && !c.pressed ? 15 : 14
            radius: height / 2
            y: Math.round((parent.height - height) / 2)
            x: c.checked ? parent.width - width - 3 : 3
            color: c.checked ? "#FFFFFF" : Theme.text2
            Behavior on x { NumberAnimation { duration: Theme.toggleMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeSpring } }
        }
    }

    contentItem: Text {
        id: label
        visible: c.showState
        text: c.text.length > 0 ? c.text : (c.checked ? c.onText : c.offText)
        font.family: Theme.font
        font.pixelSize: Theme.fsSmall
        color: Theme.text1
        verticalAlignment: Text.AlignVCenter
        rightPadding: 50
    }
}
