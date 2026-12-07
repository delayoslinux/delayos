// 하는 일: "DelayOS 사용 팁" 창이에요 — 마법사의 마지막 둘러보기 페이지(TipsPage)만 따로 보여 줘요.
// 부르는 곳: /usr/bin/delay-welcome --tips (시작 메뉴의 org.delayos.Tips.desktop).
import QtQuick
import QtQuick.Window
import DelayUI
import DelaySys

// `delay-welcome --tips` (Start menu "DelayOS 사용 팁", org.delayos.Tips.desktop): the last page of the
// welcome wizard on its own, to look at again later.
Window {
    id: win
    width: Math.min(760, Screen.desktopAvailableWidth - 40)
    height: Math.min(640, Screen.desktopAvailableHeight - 40)
    minimumWidth: 700; minimumHeight: 560
    visible: true
    title: qsTr("DelayOS 사용 팁")
    color: Theme.dark ? "#1C1C1F" : "#F3F3F5"
    Component.onCompleted: { var _ac = sys.accent(); if (_ac) Theme.accent = _ac; Theme.dark = sys.dark() }

    TipsPage {
        id: page
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top; anchors.topMargin: 28
        TPageIn { target: page }
    }

    Row {
        anchors.left: parent.left; anchors.bottom: parent.bottom; anchors.margins: 24
        spacing: 10
        SButton { text: qsTr("딜레이스토어 열기"); icon: "g:bag"; implicitHeight: 36; onClicked: sys.detach(["delay-store"]) }
        SButton { text: qsTr("설정 열기"); icon: "configure"; implicitHeight: 36; onClicked: sys.detach(["delay-settings"]) }
    }
    SButton {
        anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 24
        kind: "accent"; text: qsTr("닫기"); implicitHeight: 36
        onClicked: Qt.quit()
    }
}
