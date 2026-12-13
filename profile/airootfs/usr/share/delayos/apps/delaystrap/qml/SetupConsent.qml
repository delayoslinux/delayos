// 하는 일: Sober 를 처음 켜기 전에 한 번 묻는 창이에요 — Sober 의 약관 화면에서 [계속]을 DelayStrap 이 대신 눌러도 되는지.
// 부르는 곳: HomePage.qml 이 하나 두고, main.qml 의 app.openSetupConsent() 가 열어요. 여기서는 백엔드를 부르지 않아요(신호만 보내요).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// Consent before the guided Sober setup. Three answers, each closes the card and emits one signal:
//   agreed()     동의하고 계속: DelayStrap presses Sober's 계속 (Continue) for the person
//   manual()     Sober에서 직접 설정: Sober's own window is shown, nothing is pressed
//   cancelled()  취소 / Esc
// Same in-window card as DelaySys SDialog (dimmed backdrop, card settles from 96 %), with three buttons.
Item {
    id: root
    signal agreed()
    signal manual()
    signal cancelled()
    readonly property string termsUrl: "https://sober.vinegarhq.org/notice.txt"   // the link the install dialog uses
    anchors.fill: parent
    visible: false
    z: 900
    function open() { var was = visible; visible = true; forceActiveFocus(); if (!was) { dimIn.play(); cardIn.play() } }
    function close() { dimIn.stop(); cardIn.stop(); visible = false }
    function answer(what) { close(); if (what === "agreed") agreed(); else if (what === "manual") manual(); else cancelled() }
    Keys.onEscapePressed: root.answer("cancelled")

    Rectangle { id: backdrop; anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.45); MouseArea { anchors.fill: parent } }
    Rectangle {
        id: card
        SLight { radius: Theme.rDialog }
        anchors.centerIn: parent
        width: Math.min(500, root.width - 48)
        height: lay.implicitHeight + 48
        radius: Theme.rDialog
        color: Theme.dark ? "#171A22" : "#FFFFFF"
        border.width: 1; border.color: Theme.rim
        ColumnLayout {
            id: lay
            x: 24; y: 24; width: parent.width - 48
            spacing: 12
            SText { text: qsTr("Sober 설정을 DelayStrap이 마무리할까요?"); font.pixelSize: 17; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.Wrap }
            SText { Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 13; lineHeight: 1.2
                text: qsTr("Sober는 처음 시작할 때 자기 이용 약관을 보여 주고 [계속](Continue) 버튼을 눌러야 Roblox 앱을 내려받습니다.\n\n여기서 동의하면 Sober 이용 약관에 동의하는 것이며, DelayStrap이 그 [계속] 버튼을 대신 눌러 드립니다. 내려받는 동안의 진행 상황은 이 창에 보입니다.") }
            SText { Layout.fillWidth: true; wrapMode: Text.Wrap; role: "sub"
                text: qsTr("직접 읽고 누르고 싶으면 [Sober에서 직접 설정]을 고르세요. Sober 창이 그대로 열립니다.") }
            SButton { kind: "link"; text: qsTr("Sober 이용 약관 보기"); onClicked: sys.openUrl(root.termsUrl) }
            RowLayout {
                Layout.fillWidth: true; Layout.topMargin: 8
                spacing: 8
                SButton { text: qsTr("취소"); implicitHeight: 32; implicitWidth: 72; onClicked: root.answer("cancelled") }
                Item { Layout.fillWidth: true }
                SButton { text: qsTr("Sober에서 직접 설정"); implicitHeight: 32; onClicked: root.answer("manual") }
                SButton { kind: "accent"; text: qsTr("동의하고 계속"); implicitHeight: 32; onClicked: root.answer("agreed") }
            }
        }
    }
    SAppear { id: dimIn; target: backdrop; duration: Theme.fastMs }
    SAppear { id: cardIn; target: card; fromScale: 0.96; duration: Theme.fastMs }
}
