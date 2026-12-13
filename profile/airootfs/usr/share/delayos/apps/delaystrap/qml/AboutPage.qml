// 하는 일: 정보 페이지예요 — DelayStrap 과 Sober 가 무엇이고 누가 만들었는지, 약관 링크.
// 부르는 곳: main.qml 의 페이지 Loader(files.about), 시작 화면(Wizard.qml)의 [프로그램 정보].
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// 정보: what this is, who makes which part, licences.
Page {
    icon: "g:shield"
    title: qsTr("프로그램 정보")
    subtitle: "DelayStrap " + app.version + " · DelayOS"

    Rectangle {
        Layout.fillWidth: true; Layout.preferredHeight: ab.implicitHeight + 36; radius: Theme.rSm; color: Theme.card
        ColumnLayout {
            id: ab
            x: 18; y: 18; width: parent.width - 36; spacing: 10
            SText { Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 13
                text: qsTr("DelayStrap은 DelayOS가 직접 만든 Roblox 실행기입니다(GPL-3.0, DelayOS 저장소). Roblox를 실행하는 부분은 VinegarHQ의 Sober이며, 사용자가 Flathub에서 직접 설치합니다. DelayOS는 Sober를 포함하거나 다시 배포하지 않습니다.") }
            SText { Layout.fillWidth: true; wrapMode: Text.Wrap; role: "sub"
                text: qsTr("Sober: 무료, 소스 비공개(독점) 소프트웨어. 개인 PC에서 Roblox를 실행하는 용도로만 사용이 허락됩니다. Roblox 및 Roblox 로고는 Roblox Corporation의 상표이며, DelayStrap과 Sober는 Roblox와 관계가 없습니다. DelayStrap 아이콘은 DelayOS가 직접 그렸습니다. DelayStrap은 Bloxstrap/Voidstrap에서 구성 아이디어만 참고했고 코드는 새로 작성했습니다.") }
            Flow { Layout.fillWidth: true; spacing: 8
                SButton { kind: "link"; text: qsTr("Sober 홈페이지"); onClicked: sys.openUrl("https://sober.vinegarhq.org/") }
                SButton { kind: "link"; text: qsTr("Sober 이용 약관"); onClicked: sys.openUrl("https://sober.vinegarhq.org/notice.txt") }
                SButton { kind: "link"; text: qsTr("Sober 설정 문서"); onClicked: sys.openUrl("https://vinegarhq.org/Sober/Configuration/") }
                SButton { kind: "link"; text: "Flathub"; onClicked: sys.openUrl("https://flathub.org/apps/org.vinegarhq.Sober") } }
        }
    }
    SHeader { text: qsTr("Sober로 할 수 없는 것") }
    SText { role: "sub"; Layout.fillWidth: true; wrapMode: Text.Wrap
        text: qsTr("Roblox Studio(VinegarHQ는 Vinegar를 안내합니다), 여러 개 동시 실행(Roblox가 금지), 배포 채널 선택, FPS 해제 Fast Flag(Roblox 허용 목록에 없음). Windows용 Roblox는 Hyperion 안티치트 때문에 Wine으로 실행되지 않습니다.") }
    // 12-13 (1.1): why 모드 and Roblox 설정 · FPS are gone; main.qml's search sends "모드 커서 ..." here
    RowLayout { Layout.fillWidth: true; spacing: 8
        SHeader { text: qsTr("없앤 기능"); Layout.fillWidth: true }
        SButton { kind: "link"; Layout.alignment: Qt.AlignBottom; text: qsTr("Roblox 공지 보기"); onClicked: sys.openUrl("https://devforum.roblox.com/t/a-reminder-about-third-party-apps-launchers-and-extensions/5027773") } }
    SText { role: "sub"; Layout.fillWidth: true; wrapMode: Text.Wrap
        text: qsTr("Roblox가 2026년 12월 11일 서드파티 앱 규칙을 다시 알렸습니다. 앱의 에셋(커서, 글꼴 등)을 바꾸는 것은 허용되지 않고, 로컬 설정은 허용 목록의 성능 설정만 허용됩니다. 그래서 DelayStrap 1.1에서 모드(커서, 사망 효과음)와 Roblox 설정 파일 편집(GlobalBasicSettings_13.xml)을 없앴고, FastFlag는 허용 목록의 것만 씁니다. DelayStrap이 넣었던 모드 파일은 한 번 지웠고, 직접 넣은 다른 파일은 그대로 둡니다. 최대 프레임 속도는 Roblox 게임 안의 설정에서 바꿉니다.") }
}
