// 하는 일: Lite로 설치한 PC의 홈 화면에 나오는 "모두 설치 (Full로 전환)" 안내예요.
// 부르는 곳: store/qml/main.qml (homePage)
import QtQuick
import DelayUI
import DelaySys

// Home page, Lite installations only (win.lite: /var/lib/delay/edition = lite, older "minimal"): one click
// installs everything Full has and Lite left out (Proton, Steam, Android apps, Linux app support, more KDE apps)
// through installer.restoreFull() (job "__edition__": pkexec delay-sys-helper edition-full -> delay-edition
// restore). Shown while that job runs as well; hidden on Full.
Rectangle {
    id: lb
    readonly property var job: store.jobs["__edition__"]
    readonly property bool running: job !== undefined
    readonly property real frac: job && job.frac > 0 ? Math.min(1, job.frac) : 0
    visible: win.lite || running
    height: visible ? Math.max(92, row.implicitHeight + 36) : 0
    radius: Theme.rLg
    color: Theme.card
    border.width: 1; border.color: Theme.accentBorder
    // (the edition is read after the page is up: the banner fades up when it appears)
    SAppear { id: lbIn; target: lb }
    SAppear { id: rowIn; target: row }
    Connections { target: win; function onLiteChanged() { if (lb.visible) lbIn.play() } }
    onRunningChanged: rowIn.play()
    // a thin accent edge on the left, as the 추천 앱 row has
    Rectangle { x: 0; y: 20; width: 3; height: 28; radius: 1.5; color: Theme.accent }

    Row {
        id: row
        anchors.verticalCenter: parent.verticalCenter
        x: 22; width: parent.width - 44
        spacing: 16
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 44; height: 44; radius: Theme.rSm
            color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, Theme.dark ? 0.22 : 0.14)
            SIcon { anchors.centerIn: parent; name: lb.running ? "download" : "g:bag"; size: 22; tint: Theme.accentText }
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 44 - 16 - (btn.visible ? btn.width + 16 : 0)
            spacing: 4
            SText { width: parent.width; wrapMode: Text.Wrap; elide: Text.ElideNone; font.pixelSize: 15; font.weight: Font.DemiBold
                    text: lb.running ? qsTr("Full로 전환하는 중입니다") : qsTr("Lite로 설치되어 있습니다") }
            SText {
                width: parent.width; wrapMode: Text.Wrap; elide: Text.ElideNone; role: "sub"; font.pixelSize: 12; lineHeight: 1.25
                text: lb.running ? qsTr("필요한 것을 내려받아 설치하고 있습니다. 창을 닫아도 설치는 끝까지 진행됩니다.")
                    : qsTr("가벼운 구성이라 게임용 Proton, Steam, Android 앱, 다른 Linux 시스템의 앱을 쓰는 기능 등이 빠져 있습니다. 버튼 하나로 모두 설치해 Full로 바꿀 수 있습니다. 인터넷 연결이 필요합니다.")
            }
            SText { visible: lb.running; width: parent.width; elide: Text.ElideRight; role: "sub"; font.pixelSize: 12
                    text: lb.frac > 0 ? qsTr("설치 중 %1%").arg(Math.round(lb.frac * 100)) : (lb.job ? (lb.job.text === qsTr("대기 중") ? lb.job.text : qsTr("준비 중")) : "") }
            SProgress { visible: lb.running; width: parent.width; thickness: 3; value: lb.frac; indeterminate: lb.frac <= 0 }
        }
        SButton {
            id: btn
            anchors.verticalCenter: parent.verticalCenter
            visible: !lb.running
            width: Math.max(200, implicitWidth); implicitHeight: 38; radius: 19
            kind: "accent"; icon: "download"; text: qsTr("모두 설치 (Full로 전환)")
            onClicked: {
                if (store.jobs["__edition__"] !== undefined) return
                store.setJob("__edition__", { frac: 0, text: qsTr("대기 중") })
                installer.restoreFull()
            }
        }
    }
}
