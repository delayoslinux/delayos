import QtQuick
import QtQuick.Window
import DelayUI
import DelaySys

// Delay Engine settings (delay-winengine --settings, Settings > App compatibility > 앱별 실행 방식):
// the programs that have a remembered runtime (~/.config/delayos/engine-apps.conf, runtimes.py RuntimeApps),
// each with Automatic / Proton / Wine and Forget.
Window {
    id: win
    width: 600; height: 460
    minimumWidth: 460; minimumHeight: 300
    visible: true
    title: qsTr("앱별 실행 방식")
    color: Theme.windowBg
    Component.onCompleted: { var _ac = sys.accent(); if (_ac) Theme.accent = _ac; Theme.dark = sys.dark() }
    // delay-open may have remembered a program while the window was open
    onActiveChanged: if (active) apps.reload()
    readonly property var values: ["auto", "proton", "wine"]
    readonly property var labels: [qsTr("자동 선택"), "Proton", "Wine"]

    Column {
        id: head
        x: 24; y: 20
        width: parent.width - 48
        spacing: 4
        SText { width: parent.width; text: qsTr("앱별 실행 방식"); font.pixelSize: 20; font.weight: Font.DemiBold }
        SText {
            width: parent.width
            text: qsTr("Windows 프로그램마다 Proton과 Wine 중 무엇으로 실행할지 정합니다. 자동 선택은 Proton을 사용합니다.")
            role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; maximumLineCount: 3
        }
    }
    SText {
        visible: apps.items.length === 0
        anchors.top: head.bottom; anchors.topMargin: 24
        x: 24; width: parent.width - 48
        text: qsTr("아직 기억된 프로그램이 없습니다. Proton으로 시작되지 않은 프로그램을 Wine으로 실행하면 여기에 나타납니다.")
        role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; maximumLineCount: 4
    }
    ListView {
        id: list
        anchors.top: head.bottom; anchors.topMargin: 16
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.leftMargin: 24; anchors.rightMargin: 24; anchors.bottomMargin: 20
        clip: true
        spacing: 6
        boundsBehavior: Flickable.StopAtBounds
        model: apps.items
        delegate: SRow {
            required property var modelData
            width: list.width
            icon: "window-duplicate"
            title: modelData.name
            subtitle: modelData.path
            Row {
                spacing: 8
                SDropdown {
                    width: 120
                    anchors.verticalCenter: parent.verticalCenter
                    model: win.labels
                    currentIndex: Math.max(0, win.values.indexOf(modelData.runtime))
                    onActivated: (i) => apps.setRuntime(modelData.key, win.values[i])
                }
                SButton {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("잊기")
                    onClicked: apps.forget(modelData.key)
                }
            }
        }
    }
}
