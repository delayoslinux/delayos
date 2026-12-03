import QtQuick
import DelayUI
import DelaySys

// "추천 구성 다시 설치" (docs/ko/install-edition.md): shown on the Store's home page only on a system that was
// installed as 최소 (delay-edition status = minimal, win.edition). One click installs what the installer left
// out (browser, Windows game support, Android, office and media apps) through installer.restoreFull().
Rectangle {
    id: ed
    readonly property var job: store.jobs["__edition__"]
    readonly property bool running: !!job
    visible: win.edition === "minimal" || running
    height: visible ? Math.max(86, row.implicitHeight + 32) : 0
    radius: 12
    color: Theme.glassDark
    border.width: 1; border.color: Theme.rim
    // the banner fades up when it appears (the edition is read after the page is up); 설치 -> 진행 and back
    // cross-fades its content in place (swapMs)
    SAppear { id: edIn; target: ed }
    SAppear { id: rowIn; target: row }
    // (not onVisibleChanged: that also comes every time the home page is shown again, which has its own motion)
    Connections { target: win; function onEditionChanged() { if (ed.visible) edIn.play() } }
    onRunningChanged: rowIn.play()

    Row {
        id: row
        anchors.verticalCenter: parent.verticalCenter
        x: 20; width: parent.width - 40
        spacing: 16
        SIcon { anchors.verticalCenter: parent.verticalCenter; name: "g:bag"; size: 26; tint: Theme.accent }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 26 - 16 - 170 - 16
            spacing: 4
            SText { text: ed.running ? "추천 구성을 설치하고 있습니다" : "최소 구성으로 설치되어 있어요"; font.pixelSize: 15; font.weight: Font.DemiBold }
            SText {
                visible: !ed.running
                width: parent.width; wrapMode: Text.Wrap; role: "sub"; font.pixelSize: 12
                text: "웹 브라우저, Windows 게임 지원(Wine), Android 앱, 사무와 동영상 앱을 한 번에 설치합니다. 인터넷이 필요하고, 끝나면 일반 성능 모드로 돌아옵니다. 앱은 아래에서 하나씩 설치해도 됩니다."
            }
            SText { visible: ed.running; width: parent.width; elide: Text.ElideRight; role: "sub"; font.pixelSize: 12; text: ed.job ? ed.job.text : "" }
            SProgress { visible: ed.running; width: parent.width; thickness: 3; value: ed.job ? ed.job.frac : 0; indeterminate: !ed.job || ed.job.frac <= 0 }
        }
        SButton {
            anchors.verticalCenter: parent.verticalCenter
            visible: !ed.running
            width: 170; implicitHeight: 38; radius: 10
            kind: "accent"; icon: "download"; text: "추천 구성 다시 설치"
            onClicked: win.restoreFull()
        }
    }
}
