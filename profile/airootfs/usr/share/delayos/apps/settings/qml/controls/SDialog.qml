// 하는 일: 설정 앱 전용 확인 창이에요. 창 안에 어두운 배경과 카드로 뜨고, 확인/취소 버튼이 있어요.
// 부르는 곳: 설정 페이지 Accounts, Bluetooth, Display, Installed, Network, Power, Recovery, System, Tools (qml/pages/).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "."

// Settings version of DelaySys SDialog (same look and API): in-window modal card with a dimmed backdrop.
// A page declares its dialogs up front (Recovery has six) but most are never opened, so only an empty item
// is made with the page: the card is built at the first open() and the body items move into it.
// Opening fades the backdrop in and scales the card from 96 % (visible from the first frame); closing fades out.
Item {
    id: root
    property string title: ""
    property string text: ""
    property string acceptText: qsTr("확인")
    property string rejectText: qsTr("취소")
    property string acceptKind: "accent"
    property bool busy: false
    property int cardWidth: 400
    default property alias body: holder.data
    readonly property bool opened: visible && !closing
    property bool closing: false
    signal accepted()
    signal rejected()
    anchors.fill: parent
    visible: false
    z: 900
    // 주의(성능): 이걸 바꾸면 느려져요 — 카드는 처음 열 때 만들어요. 페이지와 같이 만들면 안 여는 창까지 만들어서 페이지가 늦게 떠요.
    function open() {
        if (!card.active) {
            card.active = true
            // 페이지가 적어 둔 내용물을 방금 만든 카드 안으로 옮겨요. 옮기는 동안 목록이 바뀌니까 먼저 따로 담아 둬요.
            var col = card.item.bodyCol, kids = []
            for (var i = 0; i < holder.children.length; i++) kids.push(holder.children[i])
            for (i = 0; i < kids.length; i++) kids[i].parent = col
        }
        closeAnim.stop(); closing = false
        visible = true; forceActiveFocus()
        // no motion: open and closed in one frame (no 40 % frame first, no fade-out frame)
        if (Theme.motion <= 0) { openAnim.stop(); opacity = 1; card.scale = 1; return }
        opacity = 0.4; card.scale = 0.96
        Theme.startAfterFrame(root, openAnim)
    }
    function close() {
        if (!visible || closing) return
        openAnim.stop()
        if (Theme.motion <= 0) { visible = false; opacity = 1; return }
        closing = true
        closeAnim.restart()
    }
    Keys.onEscapePressed: { close(); rejected() }
    // also while a field in the card has the focus (a text field may keep the key for itself)
    Shortcut { sequence: "Esc"; enabled: root.opened; onActivated: { root.close(); root.rejected() } }

    Item { id: holder; visible: false }

    ParallelAnimation {
        id: openAnim
        NumberAnimation { target: root; property: "opacity"; to: 1; duration: Theme.swapMs; easing.type: Easing.OutCubic }
        NumberAnimation { target: card; property: "scale"; to: 1; duration: Theme.pageMs; easing.type: Easing.OutCubic }
    }
    SequentialAnimation {
        id: closeAnim
        NumberAnimation { target: root; property: "opacity"; to: 0; duration: Theme.closeMs; easing.type: Easing.OutCubic }
        ScriptAction { script: { root.visible = false; root.closing = false; root.opacity = 1 } }
    }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0,0,0,0.45); MouseArea { anchors.fill: parent } }
    Loader {
        id: card
        active: false
        anchors.centerIn: parent
        sourceComponent: Rectangle {
            property alias bodyCol: bodyCol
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
    }
}
