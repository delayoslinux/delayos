// 하는 일: '앱별 실행 방식' 창. 기억해 둔 Windows 프로그램마다 자동/Proton/Wine을 고르거나 잊게 해요.
// 부르는 곳: /usr/bin/delay-winengine --settings (설정 > 앱 호환성에서 열어요). 목록은 runtimes.py의 RuntimeApps.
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
    // Lite without Proton: the Proton choice is hidden (delay-open runs every program with Wine) and the header
    // offers "Install Proton (for games)"; once it is installed the list is the full one again
    readonly property var values: apps.proton ? ["auto", "proton", "wine"] : ["auto", "wine"]
    readonly property var labels: apps.proton ? [qsTr("자동 선택"), "Proton", "Wine"] : [qsTr("자동 선택"), "Wine"]

    Column {
        id: head
        x: 24; y: 20
        width: parent.width - 48
        spacing: 4
        SText { width: parent.width; text: qsTr("앱별 실행 방식"); font.pixelSize: 20; font.weight: Font.DemiBold }
        SText {
            width: parent.width
            text: apps.proton ? qsTr("Windows 프로그램마다 Proton과 Wine 중 무엇으로 실행할지 정합니다. 자동 선택은 Proton을 사용합니다.")
                              : qsTr("Proton이 설치되어 있지 않아 모든 프로그램이 Wine으로 실행됩니다. 게임에는 Proton을 권장합니다.")
            role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; maximumLineCount: 3
        }
        SButton {
            visible: !apps.proton
            kind: "accent"; busy: apps.busy; enabled: !apps.busy
            text: qsTr("Proton 설치 (게임용)")
            onClicked: apps.installProton()
        }
        // proton-install exit 4: updates are pending, nothing was installed (no partial upgrade); update first,
        // through the normal update flow (the user's choice), then install again
        Row {
            visible: !apps.proton && apps.updateNeeded && !apps.busy
            spacing: 10
            SText { anchors.verticalCenter: parent.verticalCenter; text: qsTr("먼저 시스템 업데이트가 필요합니다"); font.pixelSize: 12; color: "#E6A817" }
            SButton { text: qsTr("시스템 업데이트"); onClicked: apps.openUpdates() }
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
                    // Proton이 없으면 고를 수 있는 칸에 'proton'이 없어요. 그렇게 적힌 프로그램은 첫 칸(자동 선택)으로 보여요.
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
