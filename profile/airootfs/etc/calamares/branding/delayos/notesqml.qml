// 하는 일: 에디션 선택 페이지(Full/Lite)예요. 고른 값은 delayos_edition에 저장돼요.
// 부르는 곳: Calamares notesqml 모듈 (settings.conf의 show 단계, 사용자 페이지 다음).
// Edition page "Choose your edition" (docs/en/install-edition.md), shown through the notesqml module; the same
// page on BIOS and UEFI. One ISO, two editions: Full (default) or Lite.
// The choice is stored in GlobalStorage as delayos_edition = "full" | "lite"; shellprocess@postinstall passes it
// on (${gs[delayos_edition]}) to delay-postinstall, which runs delay-edition apply (Lite: removes
// usr/share/delayos/minimal-remove.list from the copied image, offline) and delay-medium (Lite: without the
// Lite names). Sizes and idle RAM: InstallSizes.qml (SIZE-TODO: measured in the VM).
import io.calamares.core 1.0
import io.calamares.ui 1.0
import QtQuick
import DelayUI

Rectangle {
    id: page
    DelayStyle { id: ts }
    InstallSizes { id: sizes }
    color: ts.bg
    anchors.fill: parent

    property string choice: "full"
    Component.onCompleted: Global.insert("delayos_edition", choice)
    onChoiceChanged: Global.insert("delayos_edition", choice)

    // The file system chosen on the drive page is not in GlobalStorage yet, so both numbers are shown: btrfs (the
    // default, compressed) and ext4/xfs. The Ready page (summaryq.qml) shows the one that applies.
    function sizeText(gb) { return gb > 0 ? Tr.t("디스크 약 %1GB").replace("%1", gb.toFixed(1)) : "" }
    function plainText(gb) { return gb > 0 ? Tr.t("ext4·xfs로 설치하면 약 %1GB").replace("%1", gb.toFixed(1)) : "" }
    function ramText(mb) { return mb > 0 ? Tr.t("대기 중 메모리 약 %1MB").replace("%1", mb) : "" }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 8
        width: 640
        spacing: 0

        Text {
            text: Tr.t("에디션 선택")
            color: ts.text1
            font.family: ts.font; font.pixelSize: 28; font.weight: Font.DemiBold
        }
        Item { width: 1; height: 8 }
        Text {
            width: 640
            wrapMode: Text.WordWrap
            text: Tr.t("하나의 설치 파일에 두 가지 에디션이 들어 있습니다. 어느 쪽을 골라도 나중에 Store에서 앱을 추가하거나 제거할 수 있습니다.")
            color: ts.text2
            font.family: ts.font; font.pixelSize: 14
        }
        Item { width: 1; height: 20 }

        Repeater {
            model: [
                { key: "full", title: "Full", badge: Tr.t("추천"), glyph: "delayos-sym-squares-4.svg",
                  gb: sizes.fullGb, plainGb: sizes.fullPlainGb, ramMb: sizes.fullIdleMb,
                  sub: Tr.t("Windows 앱 + 게임 (Wine + Proton)"),
                  body: Tr.t("모든 기능이 들어 있습니다: Steam, Android 앱, 다른 Linux 시스템의 앱(.deb, .rpm), 모든 화면 효과와 KDE 앱.") },
                { key: "lite", title: "Lite", badge: "", glyph: "delayos-sym-leaf.svg",
                  gb: sizes.liteGb, plainGb: sizes.litePlainGb, ramMb: sizes.liteIdleMb,
                  sub: Tr.t("Windows 앱 (Wine) · 게임용 Proton은 Store에서 추가"),
                  body: Tr.t("가벼운 구성입니다: 데스크톱, 파일, 설정, Store, 작업 관리자, 메모장, 계산기, 터미널, 캡처, 드라이버, 입력기, 게이밍 모드. 화면 효과를 줄여 오래된 PC에서도 빠릅니다.") }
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
                        id: head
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
                        id: subLine
                        x: 46; y: 42
                        width: 640 - 46 - 24
                        wrapMode: Text.WordWrap
                        text: modelData.sub
                        color: ts.text1
                        font.family: ts.font; font.pixelSize: 13; font.weight: Font.Medium
                    }
                    Text {
                        id: body
                        x: 46; y: subLine.y + subLine.implicitHeight + 6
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
                        Rectangle {
                            visible: modelData.ramMb > 0
                            anchors.verticalCenter: parent.verticalCenter
                            width: ramLabel.implicitWidth + 16; height: 22; radius: 11
                            color: Qt.rgba(1, 1, 1, 0.07)
                            border.width: 1; border.color: Qt.rgba(1, 1, 1, 0.08)
                            Text { id: ramLabel; anchors.centerIn: parent; text: page.ramText(modelData.ramMb); color: ts.text1; font.family: ts.font; font.pixelSize: 12; font.weight: Font.Medium }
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
            text: Tr.t("Lite로 설치해도 Store의 '모두 설치 (Full로 전환)' 버튼 한 번으로 Full이 됩니다(인터넷 필요).")
            color: ts.text3
            font.family: ts.font; font.pixelSize: 12
        }
    }

    function onActivate() {}
    function onLeave() {}
}
