import QtQuick
import QtQuick.Window
import DelayUI
import DelaySys

// Delay Engine launch dialog [2 2:15] (400x150). Mac files never get here: delay-winengine hands them to delay-macapps.
Window {
    id: dlg
    Component.onCompleted: { var _ac = sys.accent(); if (_ac) Theme.accent = _ac; Theme.dark = sys.dark(); engine.start() }
    Connections { target: engine; function onCloseRequested() { Qt.quit() } }
    visible: false
    // 400x150 including the 28 px title bar
    readonly property int h: engine.state === "blocked" ? 156 : 122
    width: 400; height: h
    minimumWidth: 400; minimumHeight: h; maximumWidth: 400; maximumHeight: h
    title: qsTr("딜레이엔진")
    color: Theme.windowBg
    flags: Qt.Dialog
    // no entry animation; appears ~0.8 s after launch unless the app window was faster
    Timer { running: true; interval: 800; onTriggered: { if (engine.state === "waiting" || engine.state === "error") dlg.visible = true } }
    Connections { target: engine; function onStateChanged() { if (engine.state === "error" || engine.state === "blocked") dlg.visible = true } }
    onClosing: engine.cancel()

    Rectangle {
        x: 20; y: 16
        width: 40; height: 40; radius: Theme.rSm
        color: Theme.dark ? "#1C1F27" : "#E9EAEE"
        border.width: 1; border.color: Qt.rgba(1,1,1,0.06)
        SIcon { anchors.centerIn: parent; name: engine.state === "error" ? "g:cross" : engine.state === "blocked" ? "dialog-warning" : "window-duplicate"; size: 20; tint: engine.state === "error" ? "#E5484D" : engine.state === "blocked" ? "#E6A817" : Theme.accent }
    }
    Column {
        x: 76; y: 16
        width: parent.width - 96
        spacing: 2
        SText {
            width: parent.width
            text: engine.state === "error" ? qsTr("%1을(를) 열 수 없습니다").arg(engine.name) : engine.state === "blocked" ? qsTr("DelayOS에서 실행되지 않는 게임입니다") : qsTr("%1 여는 중...").arg(engine.name)
            font.pixelSize: 16; font.weight: Font.DemiBold
        }
        SText {
            width: parent.width
            text: engine.state === "error" || engine.state === "blocked" ? engine.message : engine.slow ? qsTr("처음 한 번은 시간이 걸릴 수 있습니다.") : engine.name
            role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; maximumLineCount: engine.state === "blocked" ? 3 : 2
        }
    }
    SProgress {
        visible: engine.state !== "error" && engine.state !== "blocked"
        x: 76; y: 74
        width: 285; thickness: 3
        indeterminate: true
    }
    Row {
        visible: engine.state === "error"
        anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 16
        spacing: 8
        SButton { text: qsTr("설정"); onClicked: { engine.openSettings(); Qt.quit() } }
        SButton { text: qsTr("닫기"); kind: "accent"; onClicked: Qt.quit() }
    }
    Row {
        visible: engine.state === "blocked"
        anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 16
        spacing: 8
        SButton { text: qsTr("그래도 실행"); onClicked: engine.runAnyway() }
        SButton { text: qsTr("닫기"); kind: "accent"; onClicked: Qt.quit() }
    }
}
