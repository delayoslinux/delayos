import QtQuick
import QtQuick.Window
import DelayUI
import DelaySys

// "Try again with Wine?" (delay-winengine --fallback FILE): asked by delay-open after a Proton start that failed.
// 420x164, the Delay Engine dialog's look; the answer goes to stdout (runtimes.py FallbackAsk).
Window {
    id: dlg
    width: 420; height: 164
    minimumWidth: 420; minimumHeight: 164; maximumWidth: 420; maximumHeight: 164
    visible: true
    title: qsTr("딜레이엔진")
    color: Theme.windowBg
    flags: Qt.Dialog
    Component.onCompleted: { var _ac = sys.accent(); if (_ac) Theme.accent = _ac; Theme.dark = sys.dark(); tryBtn.forceActiveFocus() }
    function reply(a) { ask.answer(a); Qt.quit() }
    onClosing: ask.answer("cancel")

    Shortcut { sequence: "Escape"; onActivated: dlg.reply("cancel") }
    Rectangle {
        x: 20; y: 16
        width: 40; height: 40; radius: Theme.rSm
        color: Theme.dark ? "#1C1F27" : "#E9EAEE"
        border.width: 1; border.color: Qt.rgba(1,1,1,0.06)
        SIcon { anchors.centerIn: parent; name: "dialog-warning"; size: 20; tint: "#E6A817" }
    }
    Column {
        x: 76; y: 16
        width: parent.width - 96
        spacing: 2
        SText { width: parent.width; text: ask.name; font.pixelSize: 16; font.weight: Font.DemiBold }
        SText {
            width: parent.width
            text: qsTr("이 앱이 Proton으로 시작되지 않았습니다. Wine으로 다시 시도할까요?")
            role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; maximumLineCount: 3
        }
    }
    SCheck { id: always; x: 76; y: 84; checked: true; text: qsTr("이 앱은 항상 Wine으로 실행") }
    Row {
        anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 16
        spacing: 8
        SButton { text: qsTr("취소"); onClicked: dlg.reply("cancel") }
        SButton { id: tryBtn; text: qsTr("Wine으로 시도"); kind: "accent"; onClicked: dlg.reply(always.checked ? "wine-always" : "wine-once") }
    }
}
