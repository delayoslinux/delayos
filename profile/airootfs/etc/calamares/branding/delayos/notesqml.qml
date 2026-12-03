// 7. Software (ui-spec §11.2), shown through the notesqml module: "DelayOS를 얼마나 설치할까요?"
// Full (추천, default) or Minimal (최소); docs/ko/install-edition.md.
// The choice is stored in GlobalStorage as delayos_software = "recommended" | "minimal";
// shellprocess@postinstall passes it on (${gs[delayos_software]}) to delay-postinstall, which
// installs the medium's packages (Full) or removes usr/share/delayos/minimal-remove.list and writes
// /etc/delay/mode.conf MODE=minimal (Minimal). The disk sizes are measured (InstallSizes.qml).
import io.calamares.core 1.0
import io.calamares.ui 1.0
import QtQuick

Rectangle {
    id: page
    DelayStyle { id: ts }
    InstallSizes { id: sizes }
    color: ts.bg
    anchors.fill: parent

    property string choice: "recommended"
    Component.onCompleted: Global.insert("delayos_software", choice)
    onChoiceChanged: Global.insert("delayos_software", choice)

    // The file system chosen on the drive page is not in GlobalStorage before the installation runs,
    // so both numbers are shown: btrfs (the default, compressed) and ext4/xfs. The summary page,
    // which can read the choice, shows the one that applies.
    function sizeText(gb) { return gb > 0 ? "디스크 약 " + gb.toFixed(1) + "GB 사용" : "" }
    function plainText(gb) { return gb > 0 ? "ext4·xfs로 설치하면 약 " + gb.toFixed(1) + "GB" : "" }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 8
        width: 640
        spacing: 0

        Text {
            text: "DelayOS를 얼마나 설치할까요?"
            color: ts.text1
            font.family: ts.font; font.pixelSize: 28; font.weight: Font.DemiBold
        }
        Item { width: 1; height: 8 }
        Text {
            text: "어느 쪽을 골라도 나중에 Store에서 앱을 추가하거나 제거할 수 있습니다."
            color: ts.text2
            font.family: ts.font; font.pixelSize: 14
        }
        Item { width: 1; height: 20 }

        Repeater {
            model: [
                { key: "recommended", title: "추천 (전체)", badge: "기본", glyph: "delayos-sym-squares-4.svg", gb: sizes.fullGb, plainGb: sizes.fullPlainGb,
                  body: "지금 쓰는 PC처럼 바로 사용할 수 있습니다. 웹 브라우저, Windows 게임 지원(Wine, Proton, Windows 연동), Android 앱(Waydroid), Flatpak을 쓰는 Store, DelayStrap, 사무·사진·동영상 앱과 모든 화면 효과가 들어 있습니다." },
                { key: "minimal", title: "최소", badge: "", glyph: "delayos-sym-leaf.svg", gb: sizes.minimalGb, plainGb: sizes.minimalPlainGb,
                  body: "꼭 필요한 것만 설치합니다. 데스크톱, 파일 탐색기, 설정, Store(필요한 앱은 나중에 설치), 터미널, 계산기, 한글 입력, 드라이버, 게이밍 모드. Steam과 Proton은 Store에서 고를 수 있습니다. Waydroid 이미지, 큰 앱, Wine 설정은 넣지 않으며 성능 모드는 '최소'로 시작합니다." }
            ]
            Item {
                width: 640
                height: card.height + 12
                Rectangle {
                    id: card
                    readonly property bool sel: page.choice === modelData.key
                    width: 640
                    height: body.y + body.implicitHeight + (sizeRow.visible ? 40 : 18)
                    radius: 16
                    // glass: a faint top-lit gradient and a hairline rim
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: card.sel ? Qt.rgba(0.30, 0.42, 1.0, 0.20) : (cm.containsMouse ? Qt.rgba(1, 1, 1, 0.075) : Qt.rgba(1, 1, 1, 0.055)) }
                        GradientStop { position: 1.0; color: card.sel ? Qt.rgba(0.30, 0.42, 1.0, 0.08) : Qt.rgba(1, 1, 1, 0.02) }
                    }
                    border.width: card.sel ? 1.5 : 1
                    border.color: card.sel ? ts.accent : Qt.rgba(1, 1, 1, 0.10)

                    Rectangle {   // radio
                        x: 18; y: 20
                        width: 16; height: 16; radius: 8
                        color: "transparent"
                        border.width: 1.5
                        border.color: card.sel ? ts.accent : "#6A6D76"
                        Rectangle { anchors.centerIn: parent; width: 8; height: 8; radius: 4; color: ts.accent; visible: card.sel }
                    }
                    Row {
                        x: 46; y: 17
                        spacing: 8
                        Image {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 15; height: 15; sourceSize: Qt.size(30, 30)
                            source: "file://" + ts.icons + modelData.glyph
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.title
                            color: ts.text1
                            font.family: ts.font; font.pixelSize: 15; font.weight: Font.DemiBold
                        }
                        Rectangle {
                            visible: modelData.badge !== ""
                            anchors.verticalCenter: parent.verticalCenter
                            width: badgeText.implicitWidth + 14; height: 19; radius: 9.5
                            color: ts.accentSoft
                            Text { id: badgeText; anchors.centerIn: parent; text: modelData.badge; color: "#8FA2FF"; font.family: ts.font; font.pixelSize: 11; font.weight: Font.Medium }
                        }
                    }
                    Text {
                        id: body
                        x: 46; y: 44
                        width: 640 - 46 - 24
                        wrapMode: Text.WordWrap
                        lineHeight: 1.2
                        text: modelData.body
                        color: ts.text2
                        font.family: ts.font; font.pixelSize: 13
                    }
                    Row {
                        id: sizeRow
                        visible: modelData.gb > 0
                        x: 46; y: body.y + body.implicitHeight + 10
                        spacing: 8
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: sizeLabel.implicitWidth + 16; height: 22; radius: 11
                            color: Qt.rgba(1, 1, 1, 0.07)
                            border.width: 1; border.color: Qt.rgba(1, 1, 1, 0.08)
                            Text { id: sizeLabel; anchors.centerIn: parent; text: page.sizeText(modelData.gb); color: ts.text1; font.family: ts.font; font.pixelSize: 12; font.weight: Font.Medium }
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: page.plainText(modelData.plainGb)
                            color: ts.text3; font.family: ts.font; font.pixelSize: 12
                        }
                    }
                    MouseArea {
                        id: cm
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: page.choice = modelData.key
                    }
                }
            }
        }
        Item { width: 1; height: 4 }
        Text {
            width: 640
            wrapMode: Text.WordWrap
            text: "최소로 설치해도 Store의 '추천 구성 다시 설치' 버튼 한 번으로 전체 구성으로 돌아갈 수 있습니다(인터넷 필요)."
            color: ts.text3
            font.family: ts.font; font.pixelSize: 12
        }
    }

    function onActivate() {}
    function onLeave() {}
}
