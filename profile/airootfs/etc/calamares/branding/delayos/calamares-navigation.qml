// 하는 일: 설치 프로그램 아래쪽 버튼 줄(뒤로/다음)이에요.
// 부르는 곳: Calamares가 branding.desc의 "navigation: qml,bottom" 설정으로 불러와요 (설치 프로그램 시작 때).
// Bottom button row (ui-spec §11.1): ghost "뒤로" + accent primary with a leading glyph,
// bottom-right, 32 px from the edges. Hidden on Welcome (it has its own centred button),
// during installation and on the Done page.
import io.calamares.ui 1.0
import io.calamares.core 1.0
import QtQuick
import DelayUI

Rectangle {
    id: nav
    DelayStyle { id: ts }
    color: ts.bg
    // Calamares gives a QML navigation bar a fixed height of 64 px: anything laid out for
    // more than that is cut off at the top (the buttons and "고급 모드" were clipped).
    implicitHeight: 64
    height: 64

    readonly property int cur: ViewManager.currentStepIndex
    readonly property int summaryIndex: 6   // settings.conf: 4 = users, 5 = notesqml (edition), 6 = summaryq
    readonly property bool shown: ViewManager.backAndNextVisible && cur > 0 && cur <= summaryIndex
    readonly property bool isSummary: cur === summaryIndex

    // (The "고급 모드 / 파티션 및 기술 정보 표시" switch that sat here was removed: it only stored
    // delayos_advanced, which nothing read. The advanced path is "Manual partitioning" on the Drive page.)

    Row {
        id: btns
        visible: nav.shown
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: 32
        anchors.bottomMargin: 16
        spacing: 8

        Rectangle {   // Back (ghost)
            id: back
            visible: ViewManager.backEnabled
            width: backText.implicitWidth + 32
            height: 40
            radius: 8
            color: bm.containsMouse ? Qt.rgba(1, 1, 1, 0.10) : ts.ghost
            Text {
                id: backText
                anchors.centerIn: parent
                text: Tr.t("뒤로")
                color: ts.text1
                font.family: ts.font; font.pixelSize: 14; font.weight: Font.DemiBold
            }
            MouseArea { id: bm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: ViewManager.back() }
        }

        Rectangle {   // Primary
            id: next
            width: nextRow.implicitWidth + 36
            height: 40
            radius: 8
            opacity: ViewManager.nextEnabled ? 1.0 : 0.45
            color: nm.containsMouse && ViewManager.nextEnabled ? ts.accentHover : ts.accent
            Row {
                id: nextRow
                anchors.centerIn: parent
                spacing: 8
                Image {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 16; height: 16
                    sourceSize: Qt.size(32, 32)
                    source: "file://" + ts.icons + (nav.isSummary ? "delayos-sym-check.svg" : "delayos-sym-arrow-right.svg")
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: nav.isSummary ? Tr.t("지금 설치") : Tr.t("계속")
                    color: "#FFFFFF"
                    font.family: ts.font; font.pixelSize: 14; font.weight: Font.DemiBold
                }
            }
            MouseArea {
                id: nm
                anchors.fill: parent
                hoverEnabled: true
                enabled: ViewManager.nextEnabled
                cursorShape: Qt.PointingHandCursor
                onClicked: ViewManager.next()
            }
        }
    }
}
