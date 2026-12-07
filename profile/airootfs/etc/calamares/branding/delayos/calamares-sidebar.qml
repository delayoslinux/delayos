// 하는 일: 설치 프로그램 위쪽 단계 표시줄과 종료 버튼이에요.
// 부르는 곳: Calamares가 branding.desc의 "sidebar: qml,top" 설정으로 불러와요 (설치 프로그램 시작 때).
// Top stepper (ui-spec §11.1): "지역 · 드라이브 · 사용자 · 설치" (the order of Windows Setup)
// + the power button in the top-right corner (quit the installer).
// Calamares step indexes come from settings.conf "sequence"; STEP_OF maps them to the stepper.
import io.calamares.ui 1.0
import io.calamares.core 1.0
import QtQuick
import DelayUI

Rectangle {
    id: bar
    DelayStyle { id: ts }
    color: ts.bg
    implicitHeight: 56
    height: 56

    // settings.conf show order: 0 welcomeq, 1 locale, 2 keyboard, 3 partition, 4 users, 5 notesqml (edition:
    // Full / Lite), 6 summaryq, 7 (exec), 8 finishedq. (The "네트워크" step was never a page.)
    readonly property var labels: [Tr.t("지역"), Tr.t("드라이브"), Tr.t("사용자"), Tr.t("에디션"), Tr.t("설치")]
    readonly property var stepOf: [-1, 0, 0, 1, 2, 3, 4, -1, -1]
    readonly property int cur: ViewManager.currentStepIndex
    readonly property int curStep: (cur >= 0 && cur < stepOf.length) ? stepOf[cur] : -1
    // The stepper is shown only on the Region … Ready pages.
    readonly property bool stepperVisible: curStep >= 0

    Row {
        id: steps
        visible: bar.stepperVisible
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 24
        spacing: 14
        Repeater {
            model: bar.labels
            Row {
                spacing: 6
                readonly property bool done: index < bar.curStep
                readonly property bool current: index === bar.curStep
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.current ? 30 : 7
                    height: parent.current ? 9 : 7
                    radius: height / 2
                    color: parent.current ? ts.accent : (parent.done ? ts.accentDim : ts.upcoming)
                    Behavior on width { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData
                    font.family: ts.font
                    font.pixelSize: 12
                    font.weight: parent.current ? Font.DemiBold : Font.Normal
                    color: parent.current ? "#FFFFFF" : (parent.done ? ts.text2 : ts.text3)
                }
            }
        }
    }

    // power glyph (16 px, text-2): quit the installer
    Rectangle {
        id: power
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.rightMargin: 16
        anchors.topMargin: 16
        width: 28; height: 28; radius: 6
        color: pm.containsMouse ? ts.ghost : "transparent"
        Image {
            anchors.centerIn: parent
            width: 16; height: 16
            sourceSize: Qt.size(32, 32)
            source: "file://" + ts.icons + "delayos-sym-power.svg"
            opacity: pm.containsMouse ? 1.0 : 0.65
        }
        MouseArea {
            id: pm
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: ViewManager.quit()
        }
    }
}
