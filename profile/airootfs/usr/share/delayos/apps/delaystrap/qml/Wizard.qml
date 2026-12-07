// 하는 일: 처음 실행할 때 보이는 설정 마법사예요(시작 → 바로 가기 → 설정 → 모드 → 외관 → 관리자 → 완료).
// 부르는 곳: main.qml 의 Loader 가 ui.json 의 setupDone 이 false 일 때 불러와요(설정 › 처음 설정 다시 하기도 여기로).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// First-run setup: 시작 → 바로 가기 → 설정(프리셋) → 모드 → 외관 → 관리자 → 완료, with 닫기 / 뒤로 / 다음.
// The middle steps are the settings pages themselves (one Loader, only the current step exists).
Item {
    id: wz
    property int step: 0
    readonly property var steps: ["", "ShortcutsPage.qml", "SoberPage.qml", "ModsPage.qml", "LookPage.qml", "ManagerPage.qml", ""]
    readonly property int last: steps.length - 1
    function finish(page) { app.setUi("setupDone", true); app.wizard = false; app.page = page }

    Loader {
        id: endL
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: bar.top }
        active: wz.step === 0 || wz.step === wz.last
        sourceComponent: wz.step === 0 ? welcome : done
    }
    Loader {
        id: stepL
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: bar.top }
        // 주의(성능): 이걸 바꾸면 느려져요 — 지금 단계의 페이지 하나만 만들어요(지나간 단계는 없애요)
        active: wz.step > 0 && wz.step < wz.last
        source: active ? wz.steps[wz.step] : ""
    }
    // 주의(성능): 이걸 바꾸면 느려져요 — 투명도만 바꿔요. 크기까지 바꾸면 누른 뒤 첫 프레임이 1.5~2 ms 늦어요(측정함)
    // 다음 / 뒤로: the next step is complete in the first frame and fades up from 35 % (opacity only: growing it
    // from 98.5 % made the first frame of the click 1.5-2 ms slower with the CPU scene graph, measured)
    SAppear { id: stepIn; targets: [endL, stepL]; duration: Theme.pageMs }
    onStepChanged: stepIn.play()

    Component {
        id: welcome
        Page {
            icon: "g:gamepad"; title: qsTr("DelayStrap 시작하기")
            subtitle: qsTr("몇 가지만 정하면 됩니다. 나중에 언제든 바꿀 수 있습니다.")
            SText { Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 13; lineHeight: 1.25
                text: qsTr("DelayOS는 Sober로 Roblox를 실행합니다. Sober는 VinegarHQ가 만든 무료 비공식 프로그램으로 Roblox의 Android 앱을 Linux에서 그대로 돌립니다. Windows용 Roblox는 안티치트 때문에 Linux에서 실행되지 않습니다.\n\n처음 플레이할 때 Flathub에서 Sober를 설치하고, Sober가 Roblox 앱을 내려받습니다. 기본 설정은 입력 지연이 가장 적은 '저지연' 프리셋입니다.") }
            SRow { Layout.topMargin: 10; icon: "g:package"; title: "Sober"
                   subtitle: app.st.installed ? qsTr("설치되어 있습니다 ") + (app.st.version ? "(" + app.st.version + ")" : "") : qsTr("아직 설치되지 않았습니다. 마지막 단계에서 설치할 수 있습니다.") }
        }
    }
    Component {
        id: done
        Page {
            icon: "g:check"; title: qsTr("완료")
            subtitle: qsTr("준비가 끝났습니다. 웹사이트에서 [플레이]를 눌러도 이 런처로 Roblox가 시작됩니다.")
            SText { role: "sub"; Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 13; text: qsTr("무엇을 하시겠습니까?") }
            SRow { Layout.maximumWidth: 560; icon: "g:monitor"; title: qsTr("설정하기"); subtitle: qsTr("모든 기능을 둘러보고 조정합니다"); chevron: true; onClicked: wz.finish("sober") }
            SRow { Layout.maximumWidth: 560; icon: "g:power"; title: app.st.installed ? qsTr("Roblox 실행하기") : qsTr("Roblox 설치 및 실행하기")
                   subtitle: app.st.installed ? qsTr("바로 플레이합니다") : qsTr("Sober를 설치한 뒤 Roblox를 시작합니다"); chevron: true
                   onClicked: { wz.finish("home"); app.play(app.pendingUri) } }
            SRow { Layout.maximumWidth: 560; icon: "g:shield"; title: qsTr("프로그램 정보"); subtitle: qsTr("DelayOS가 만든 런처입니다. Sober는 VinegarHQ가 만듭니다."); chevron: true
                   onClicked: wz.finish("about") }
        }
    }

    Rectangle {
        id: bar
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 64; color: "transparent"
        Rectangle { width: parent.width; height: 1; color: Theme.rim }
        Row {   // step dots
            anchors.centerIn: parent; spacing: 6
            Repeater { model: wz.steps.length
                // (no width animation: it moved the Row's layout on every frame; the step page itself has the motion)
                Rectangle { width: index === wz.step ? 18 : 6; height: 6; radius: 3; color: index === wz.step ? Theme.accent : Theme.sliderTrack } }
        }
        SButton { anchors { left: parent.left; leftMargin: 24; verticalCenter: parent.verticalCenter }
                  text: qsTr("닫기"); implicitWidth: 92; implicitHeight: 34; onClicked: wz.step === wz.last ? wz.finish("home") : app.close() }
        Row {
            anchors { right: parent.right; rightMargin: 24; verticalCenter: parent.verticalCenter }
            spacing: 8
            SButton { text: qsTr("뒤로"); implicitWidth: 92; implicitHeight: 34; enabled: wz.step > 0; onClicked: wz.step-- }
            SButton { kind: "accent"; text: wz.step === wz.last ? qsTr("마침") : qsTr("다음"); implicitWidth: 112; implicitHeight: 34
                      onClicked: wz.step === wz.last ? wz.finish("home") : wz.step++ }
        }
    }
}
