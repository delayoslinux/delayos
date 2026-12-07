// 하는 일: 둘러보기 내용이에요 — 시작 버튼·Store·설정·파일 탐색기 안내와 Windows 단축키 표.
// 부르는 곳: welcome/qml/main.qml 의 마지막 페이지와 tipswin.qml 이 `TipsPage { … }` 로 써요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// "Getting around" for people coming from Windows: where things are, how apps get installed, the Windows
// keys that work. Shown as the last page of the welcome wizard (main.qml, first login of an installed
// system) and on its own by `delay-welcome --tips` (tipswin.qml, Start menu "DelayOS 사용 팁").
// Every key listed here is set in etc/skel/.config/kglobalshortcutsrc (docs/en/keyboard-shortcuts.md).
ColumnLayout {
    id: tips
    property string heading: qsTr("DelayOS 둘러보기")
    spacing: 10

    SText { Layout.alignment: Qt.AlignHCenter; text: tips.heading; font.pixelSize: 26; font.weight: Font.DemiBold }
    SText { Layout.alignment: Qt.AlignHCenter; text: qsTr("Windows를 쓰던 방식 그대로 쓰면 됩니다."); role: "sub"; font.pixelSize: 14 }
    Item { width: 1; height: 4 }

    GridLayout {
        Layout.alignment: Qt.AlignHCenter
        columns: 2; columnSpacing: 12; rowSpacing: 12
        Repeater {
            model: [
                { icon: "", title: qsTr("시작 버튼"), color: "",
                  desc: qsTr("화면 아래 독에 있는 DelayOS 로고입니다. Win 키를 눌러도 열립니다.") },
                { icon: "g:bag", title: "Store", color: "#4D6BFE",
                  desc: qsTr("앱은 Store에서 찾아 설치합니다. Windows 프로그램(.exe)은 두 번 클릭하면 딜레이엔진으로 열립니다.") },
                { icon: "configure", title: qsTr("설정"), color: "#8E8E95",
                  desc: qsTr("Wi-Fi, 화면, 업데이트, 계정은 설정에서 바꿉니다.") },
                { icon: "system-file-manager", title: qsTr("파일 탐색기"), color: "#E8B23A",
                  desc: qsTr("문서, 사진, 다운로드, USB 메모리는 파일 탐색기에서 엽니다.") }
            ]
            Rectangle {
                Layout.preferredWidth: 314; Layout.preferredHeight: 84
                radius: Theme.rMd; color: Theme.card
                RowLayout {
                    anchors.fill: parent; anchors.margins: 14; spacing: 12
                    Item {
                        Layout.preferredWidth: 36; Layout.preferredHeight: 36; Layout.alignment: Qt.AlignTop
                        Image { anchors.fill: parent; visible: modelData.icon === ""; source: "file:///usr/share/delayos/logo/delayos.svg"; sourceSize: Qt.size(72, 72) }
                        STile { visible: modelData.icon !== ""; icon: modelData.icon; glyph: modelData.color || Theme.text2; size: 36 }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true; Layout.alignment: Qt.AlignTop; spacing: 3
                        SText { text: modelData.title; font.pixelSize: 14; font.weight: Font.DemiBold }
                        SText { text: modelData.desc; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true; maximumLineCount: 3; elide: Text.ElideRight }
                    }
                }
            }
        }
    }

    Item { width: 1; height: 2 }
    SText { Layout.alignment: Qt.AlignHCenter; text: qsTr("Windows 단축키도 그대로 됩니다"); font.pixelSize: 14; font.weight: Font.DemiBold }
    GridLayout {
        Layout.alignment: Qt.AlignHCenter
        columns: 2; columnSpacing: 12; rowSpacing: 5
        Repeater {
            model: [["Win", qsTr("시작 메뉴 열기")], ["Win + E", qsTr("파일 탐색기")],
                    ["Win + I", qsTr("설정")], ["Win + S", qsTr("검색")],
                    ["Win + V", qsTr("클립보드 기록")], ["Win + Shift + S", qsTr("화면 캡처")],
                    ["Win + G", qsTr("게임 모드")], ["Win + Space", qsTr("입력 언어 바꾸기")]]
            Rectangle {
                width: 314; height: 30; radius: Theme.rSm; color: Theme.dark ? "#26262A" : "#FFFFFF"
                Row {
                    x: 10; anchors.verticalCenter: parent.verticalCenter; spacing: 10
                    Rectangle {
                        height: 22; width: kt.implicitWidth + 14; radius: Theme.rXs; color: Theme.card2; anchors.verticalCenter: parent.verticalCenter
                        SText { id: kt; anchors.centerIn: parent; text: modelData[0]; font.pixelSize: 11; font.weight: Font.DemiBold }
                    }
                    SText { text: modelData[1]; role: "sub"; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter }
                }
            }
        }
    }
}
