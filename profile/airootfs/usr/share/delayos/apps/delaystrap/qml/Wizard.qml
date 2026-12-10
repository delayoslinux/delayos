// 하는 일: 처음 실행할 때 보이는 시작 화면이에요 — 한 장짜리예요([Roblox 설치 및 실행] / [설정 둘러보기] / 프로그램 정보).
// 부르는 곳: main.qml 의 Loader 가 ui.json 의 setupDone 이 false 일 때 불러와요(설정 › 처음 설정 다시 하기도 여기로).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// First run: one screen instead of the old seven steps. What the steps showed are the normal pages
// (바로 가기, 설정, 모드, 외관, 관리자), reached from the sidebar after either choice. Picking anything
// writes setupDone, so this screen is shown once.
Item {
    id: wz
    function finish(page) { app.setUi("setupDone", true); app.wizard = false; app.page = page }

    ColumnLayout {
        id: col
        anchors.centerIn: parent
        width: Math.min(parent.width - 64, 620)
        spacing: 10

        SAppIcon { source: "delayos-delaystrap"; size: 64; Layout.alignment: Qt.AlignHCenter }
        SText { text: qsTr("DelayStrap에 오신 것을 환영합니다"); role: "title"; Layout.alignment: Qt.AlignHCenter; Layout.topMargin: 6 }
        SText { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; role: "sub"; font.pixelSize: 13; lineHeight: 1.25
            text: qsTr("DelayOS는 Sober로 Roblox를 실행합니다. Sober는 VinegarHQ가 만든 무료 비공식 프로그램이며, 처음 한 번 Flathub에서 설치한 뒤 Roblox 앱을 내려받습니다. 설정은 나중에 언제든 바꿀 수 있습니다.") }
        SText { visible: app.pendingUri !== ""; Layout.alignment: Qt.AlignHCenter; role: "sub"; color: Theme.accentText
            text: qsTr("웹사이트에서 연 게임이 기다리고 있습니다") }

        RowLayout {
            Layout.fillWidth: true; Layout.topMargin: 14; spacing: 12
            Repeater {
                // (a fixed list of two: the choices differ only in words, icon and what the click does)
                model: [
                    { main: true, glyph: app.st.installed ? "g:power" : "g:package",
                      head: app.st.installed ? qsTr("Roblox 실행") : qsTr("Roblox 설치 및 실행"),
                      sub: app.st.installed ? qsTr("바로 플레이합니다") : qsTr("Sober를 설치한 뒤 Roblox를 시작합니다") },
                    { main: false, glyph: "g:monitor", head: qsTr("설정 둘러보기"),
                      sub: qsTr("프리셋, 바로 가기, 모드, 외관을 먼저 살펴봅니다") }
                ]
                Rectangle {
                    id: choice
                    required property var modelData
                    Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.preferredHeight: 148
                    radius: Theme.rMd
                    color: choice.modelData.main ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, cma.containsMouse ? 0.30 : 0.22)
                                                 : (cma.containsMouse ? Theme.cardHover : Theme.card)
                    border.width: 1; border.color: choice.modelData.main ? Theme.accentBorder : Theme.rim
                    ColumnLayout {
                        anchors.fill: parent; anchors.margins: 18; spacing: 6
                        STile { icon: choice.modelData.glyph; glyph: Theme.accent; size: 40 }
                        Item { Layout.fillHeight: true }
                        SText { text: choice.modelData.head; font.pixelSize: 16; font.weight: Font.DemiBold; Layout.fillWidth: true; elide: Text.ElideRight }
                        SText { text: choice.modelData.sub; role: "sub"; Layout.fillWidth: true; wrapMode: Text.Wrap }
                    }
                    MouseArea {
                        id: cma
                        anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus)
                        Keys.onPressed: (e) => Theme.keyClick(e, cma)
                        onClicked: {
                            if (choice.modelData.main) { wz.finish("home"); app.play(app.pendingUri) }
                            else wz.finish("sober")
                        }
                    }
                }
            }
        }

        SButton { kind: "link"; text: qsTr("프로그램 정보"); Layout.alignment: Qt.AlignHCenter; Layout.topMargin: 4; onClicked: wz.finish("about") }
    }
}
