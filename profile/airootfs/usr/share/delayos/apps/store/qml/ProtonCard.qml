// 하는 일: Lite에서 Proton이 없을 때 나오는 "Proton 권장" 안내와 설치 버튼이에요.
// 부르는 곳: store/qml/GamesPage.qml, AppPage.qml
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// "Proton 권장" on Lite (win.needProton: Lite and no proton-delayos / umu-launcher): Steam's Windows games
// need Proton. One click installs it (win.installProton -> installer.installProton, job "__proton__":
// pkexec delay-sys-helper proton-install). Shown on the 게임 page, a Steam game's panel and Steam's app page;
// it goes away when the job has ended well (main.qml reloads the edition state).
Rectangle {
    id: pc
    property bool show: true
    property bool compact: false
    readonly property var job: store.jobs["__proton__"]
    readonly property bool running: job !== undefined
    readonly property real frac: job && job.frac > 0 ? Math.min(1, job.frac) : 0
    visible: show && (win.needProton || running)
    implicitHeight: visible ? lay.implicitHeight + (compact ? 24 : 32) : 0
    height: implicitHeight
    radius: Theme.rMd
    color: Qt.rgba(0.88, 0.63, 0.19, Theme.dark ? 0.12 : 0.10)
    border.width: 1; border.color: Qt.rgba(0.88, 0.63, 0.19, 0.35)

    RowLayout {
        id: lay
        x: compact ? 14 : 18; width: parent.width - 2 * x
        anchors.verticalCenter: parent.verticalCenter
        spacing: 14
        SIcon { visible: !pc.compact; Layout.alignment: Qt.AlignVCenter; name: "g:gamepad"; size: 22; tint: Theme.dark ? "#F0C060" : "#8A5A00" }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            SText { Layout.fillWidth: true; wrapMode: Text.Wrap; elide: Text.ElideNone; font.pixelSize: pc.compact ? 13 : 14; font.weight: Font.DemiBold
                    text: pc.running ? qsTr("Proton을 설치하는 중입니다") : qsTr("Proton 권장") }
            SText {
                visible: !pc.running
                Layout.fillWidth: true; wrapMode: Text.Wrap; elide: Text.ElideNone; role: "sub"; font.pixelSize: 12; lineHeight: 1.2
                text: qsTr("Lite에는 Proton이 들어 있지 않습니다. Steam의 Windows용 게임을 실행하려면 한 번 설치하세요. 인터넷 연결이 필요합니다.")
            }
            SText { visible: pc.running; Layout.fillWidth: true; role: "sub"; font.pixelSize: 12; elide: Text.ElideRight
                    text: pc.frac > 0 ? qsTr("설치 중 %1%").arg(Math.round(pc.frac * 100)) : qsTr("준비하는 중…") }
            SProgress { visible: pc.running; Layout.fillWidth: true; thickness: 3; value: pc.frac; indeterminate: pc.frac <= 0 }
        }
        SButton {
            visible: !pc.running
            Layout.alignment: Qt.AlignVCenter
            implicitHeight: 34; radius: 17; kind: "accent"; icon: "download"; text: qsTr("Proton 설치 (게임용)")
            onClicked: win.installProton()
        }
    }
}
