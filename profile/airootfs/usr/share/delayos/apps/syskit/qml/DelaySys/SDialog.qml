// 하는 일: 화면을 어둡게 덮고 가운데에 뜨는 대화 상자예요.
// 부르는 곳: delaystrap, drivers, store의 QML. 설정 페이지는 settings/qml/controls/의 같은 이름 파일을 대신 써요.
import QtQuick
import QtQuick.Layouts
import DelayUI

// In-window modal card with a dimmed backdrop. Fill `body`, set buttons via accept/reject texts.
// Opening: the backdrop and the card are there in the first frame (35 % opacity), the card settles from 96 %
// size (opacity + scale only, Theme.fastMs; instant with Theme.motion 0). Closing is immediate.
Item {
    id: root
    property string title: ""
    property string text: ""
    property string acceptText: qsTr("확인")
    property string rejectText: qsTr("취소")
    property string acceptKind: "accent"
    property bool busy: false
    property int cardWidth: 400
    default property alias body: bodyCol.data
    signal accepted()
    signal rejected()
    anchors.fill: parent
    visible: false
    z: 900
    function open() { var was = visible; visible = true; forceActiveFocus(); if (!was) { dimIn.play(); cardIn.play() } }
    function close() { dimIn.stop(); cardIn.stop(); visible = false }
    Keys.onEscapePressed: { close(); rejected() }

    Rectangle { id: backdrop; anchors.fill: parent; color: Qt.rgba(0,0,0,0.45); MouseArea { anchors.fill: parent } }
    Rectangle {
        id: card
        SLight { z: 0; radius: Theme.rDialog }
        anchors.centerIn: parent
        width: root.cardWidth
        height: lay.implicitHeight + 48
        radius: Theme.rDialog
        color: Theme.dark ? "#171A22" : "#FFFFFF"
        border.width: 1; border.color: Theme.rim
        ColumnLayout {
            id: lay
            x: 24; y: 24; width: parent.width - 48
            spacing: 12
            SText { text: root.title; font.pixelSize: 17; font.weight: Font.DemiBold; Layout.fillWidth: true; visible: text !== "" }
            SText { text: root.text; role: "sub"; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true; visible: text !== "" }
            ColumnLayout { id: bodyCol; Layout.fillWidth: true; spacing: 8 }
            RowLayout {
                Layout.fillWidth: true; Layout.topMargin: 8
                spacing: 8
                Item { Layout.fillWidth: true }
                SButton { text: root.rejectText; visible: text !== ""; implicitHeight: 32; implicitWidth: 88; onClicked: { root.close(); root.rejected() } }
                SButton { text: root.acceptText; kind: root.acceptKind; busy: root.busy; implicitHeight: 32; implicitWidth: 88; onClicked: root.accepted() }
            }
        }
    }
    SAppear { id: dimIn; target: backdrop; duration: Theme.fastMs }
    SAppear { id: cardIn; target: card; fromScale: 0.96; duration: Theme.fastMs }
}
