// 하는 일: 자동 설치 진행 화면(전체 화면)과 계정 입력 칸을 그려요.
// 부르는 곳: delay-autoinstall-ui가 불러와요 (라이브 세션 로그인 때, delay.autoinstall=1로 부팅한 경우만).
// Progress screen of the unattended installation (delay-autoinstall-ui). DelayOS dark glass,
// accent #4D6BFE (docs/ko/brand.md). The account form sits next to the progress so the user can fill
// it in while the system is being copied.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import DelayUI

Window {
    id: win
    visible: true
    visibility: Window.FullScreen
    // 테두리 없이 항상 맨 위에 떠요. 설치하는 동안 다른 창이 이 화면을 가리지 않게 해요.
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    title: Tr.t("DelayOS 설치")
    color: "#0B1022"

    readonly property color accent: "#4D6BFE"
    readonly property color text1: "#F2F4FA"
    readonly property color text2: "#A9B3CC"
    readonly property color glass: "#14FFFFFF"
    readonly property color rim: "#26FFFFFF"
    property string formError: ""

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            orientation: Gradient.Vertical
            GradientStop { position: 0; color: "#121B3D" }
            GradientStop { position: 1; color: "#0B1022" }
        }
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - 96, 1040)
        spacing: 28

        RowLayout {
            spacing: 14
            Rectangle { width: 40; height: 40; radius: 20; gradient: Gradient {
                GradientStop { position: 0; color: "#C5CEFF" } GradientStop { position: 0.5; color: "#6480FF" } GradientStop { position: 1; color: "#3350D8" } } }
            Label { text: Tr.t("DelayOS 설치"); color: win.text1; font.pixelSize: 30; font.bold: true }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 24

            // ---- progress
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 300
                radius: 22; color: win.glass; border.color: installer.state === "failed" ? "#FF5C6C" : win.rim
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 30; spacing: 14
                    Label {
                        text: installer.state === "failed" ? Tr.t("설치하지 못했습니다") : installer.state === "done" ? Tr.t("설치가 끝났습니다") : installer.step
                        color: win.text1; font.pixelSize: 24; font.bold: true; wrapMode: Text.WordWrap; Layout.fillWidth: true
                    }
                    Label {
                        text: installer.state === "failed" ? installer.error : installer.detail
                        color: installer.state === "failed" ? "#FFB0B8" : win.text2; font.pixelSize: 16; wrapMode: Text.WordWrap; Layout.fillWidth: true
                    }
                    Item { Layout.fillHeight: true }
                    Rectangle {
                        Layout.fillWidth: true; height: 10; radius: 5; color: "#26FFFFFF"
                        visible: installer.state !== "failed"
                        Rectangle {
                            width: parent.width * Math.max(0.02, installer.percent / 100); height: parent.height; radius: 5
                            gradient: Gradient { orientation: Gradient.Horizontal
                                GradientStop { position: 0; color: "#7C93FF" } GradientStop { position: 1; color: win.accent } }
                            Behavior on width { NumberAnimation { duration: 600; easing.type: Easing.OutCubic } }
                        }
                    }
                    Label {
                        visible: installer.state !== "failed"
                        text: installer.state === "done" ? (installer.rebootIn > 0 ? Tr.t("%1초 뒤 DelayOS로 다시 시작합니다").replace("%1", installer.rebootIn) : Tr.t("다시 시작하는 중…"))
                              : Tr.t("%1%  ·  PC를 끄지 마세요. 20~40분쯤 걸립니다.").replace("%1", installer.percent)
                        color: win.text2; font.pixelSize: 15
                    }
                    Button {
                        visible: installer.state === "failed"
                        text: Tr.t("다시 시작 (Windows로 돌아가기)")
                        onClicked: installer.reboot()
                    }
                }
            }

            // ---- account
            Rectangle {
                Layout.preferredWidth: 400
                Layout.preferredHeight: 300
                radius: 22; color: win.glass
                border.color: installer.state === "account" && !installer.accountSent ? win.accent : win.rim
                visible: installer.state !== "failed"
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 26; spacing: 10
                    visible: !installer.accountSent
                    Label { text: Tr.t("사용자 계정"); color: win.text1; font.pixelSize: 20; font.bold: true }
                    TextField { id: fullname; Layout.fillWidth: true; placeholderText: Tr.t("이름 (예: 홍길동)"); font.pixelSize: 15 }
                    // 로그인 이름 규칙은 delay-autoinstall-ui, delay-autoinstall의 검사와 같아야 해요.
                    TextField { id: user; Layout.fillWidth: true; placeholderText: Tr.t("로그인 이름 (영문 소문자, 예: gildong)"); font.pixelSize: 15
                                validator: RegularExpressionValidator { regularExpression: /[a-z_][a-z0-9_-]{0,30}/ } }
                    TextField { id: pw1; Layout.fillWidth: true; placeholderText: Tr.t("암호"); echoMode: TextInput.Password; font.pixelSize: 15 }
                    TextField { id: pw2; Layout.fillWidth: true; placeholderText: Tr.t("암호 확인"); echoMode: TextInput.Password; font.pixelSize: 15 }
                    Label { text: win.formError !== "" ? win.formError : installer.accountError; color: "#FFB0B8"; visible: text.length > 0; wrapMode: Text.WordWrap; Layout.fillWidth: true; font.pixelSize: 13 }
                    Button {
                        text: Tr.t("계정 만들기"); Layout.alignment: Qt.AlignRight
                        onClicked: {
                            if (pw1.text !== pw2.text) { win.formError = Tr.t("두 암호가 다릅니다."); return }
                            win.formError = installer.sendAccount(fullname.text, user.text, pw1.text)
                            if (win.formError === "") { pw1.text = ""; pw2.text = "" }
                        }
                    }
                }
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 26; spacing: 10
                    visible: installer.accountSent
                    Label { text: Tr.t("계정 정보를 받았습니다"); color: win.text1; font.pixelSize: 20; font.bold: true }
                    Label { text: Tr.t("설치가 끝나면 이 이름과 암호로 로그인합니다."); color: win.text2; font.pixelSize: 15; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                    Item { Layout.fillHeight: true }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            text: Tr.t("DelayOS 설치 도우미가 준비한 자동 설치입니다. Windows와 다른 파티션은 건드리지 않고, 준비한 빈 공간에만 설치합니다. 기록: /run/delay-autoinstall/log.txt")
            color: "#7C86A2"; font.pixelSize: 13; wrapMode: Text.WordWrap
        }
    }
}
