// 하는 일: 여러 항목 중 하나를 고르는 드롭다운이에요.
// 부르는 곳: delaystrap, store, winengine의 QML. 설정 페이지는 settings/qml/controls/의 같은 이름 파일을 대신 써요.
import QtQuick
import QtQuick.Controls.Basic as C
import DelayUI

// 163x32 field dropdown with a chevron (§8.1). model: array of strings.
Rectangle {
    id: root
    property var model: []
    property int currentIndex: 0
    // 고른 값을 currentIndex에 직접 쓰지 않아요. 쓰면 페이지가 걸어 둔 바인딩이 끊겨요.
    // Picking an item never writes `currentIndex` (that would end the page's binding to the real state):
    // `index` shows the pick until `currentIndex` changes; a pick the page did not take goes back by itself.
    property int _pend: -2
    readonly property int index: _pend > -2 ? _pend : currentIndex
    function sync() { _pend = -2 }
    onCurrentIndexChanged: _pend = -2
    onModelChanged: _pend = -2
    Timer { id: pendT; interval: 2500; onTriggered: root._pend = -2 }
    property string displayText: (model && index >= 0 && index < model.length) ? model[index] : ""
    signal activated(int index)
    implicitWidth: 163
    implicitHeight: 32
    radius: height / 2
    color: ma.containsMouse ? Qt.lighter(Theme.field, Theme.dark ? 1.12 : 0.98) : Theme.field
    border.width: 1
    border.color: pop.opened ? Theme.accentBorder : Theme.fieldBorder
    opacity: enabled ? 1 : 0.45

    SText {
        anchors.left: parent.left; anchors.leftMargin: 10
        anchors.right: chev.left; anchors.rightMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        text: root.displayText
        font.pixelSize: 13
    }
    SIcon { id: chev; name: "arrow-down"; size: 12; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter }
    MouseArea { id: ma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pop.opened ? pop.close() : pop.open() }
    function pick(i) { if (i < 0 || !model || i >= model.length) return; root._pend = i; pendT.restart(); pop.close(); root.activated(i) }
    // keyboard: Tab / ↑ ↓ reach it; Space / Enter open the list (↑ ↓ move, Enter picks, Esc closes); ← → step the value
    activeFocusOnTab: true
    onActiveFocusChanged: Theme.focusRing(root, activeFocus)
    Keys.onPressed: (e) => {
        if (Theme.isActivate(e)) { if (pop.opened) pop.close(); else pop.open() }
        else if (e.key === Qt.Key_Left || e.key === Qt.Key_Right) root.pick(root.index + (e.key === Qt.Key_Right ? 1 : -1))
        else if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) Theme.focusStep(root, e.key === Qt.Key_Down)
        else return
        e.accepted = true
    }

    C.Popup {
        id: pop
        y: root.height + 4
        width: Math.max(root.width, 140)
        padding: 4
        height: Math.min(list.contentHeight + 8, 320)
        focus: true
        background: Rectangle { color: Theme.dark ? "#2B2B2F" : "#FFFFFF"; radius: Theme.rMd; border.color: Theme.rim; border.width: 1; SLight { radius: Theme.rMd } }
        // opens visible from the first frame and drops 6 px into place; closes back up (opacity + translation)
        enter: Transition { ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0.3; to: 1; duration: Theme.popMs; easing.type: Easing.OutCubic }
            NumberAnimation { property: "y"; from: root.height - 2; to: root.height + 4; duration: Theme.popMs; easing.type: Easing.OutCubic } } }
        exit: Transition { ParallelAnimation {
            NumberAnimation { property: "opacity"; to: 0; duration: Theme.closeMs; easing.type: Easing.InCubic }
            NumberAnimation { property: "y"; to: root.height - 2; duration: Theme.closeMs; easing.type: Easing.InCubic } } }
        onAboutToShow: { list.currentIndex = Math.max(0, root.index); list.highlightMoveDuration = 0 }
        onOpened: { list.positionViewAtIndex(Math.max(0, root.index), ListView.Contain); list.highlightMoveDuration = Theme.slideMs; list.forceActiveFocus() }
        ListView {
            id: list
            anchors.fill: parent
            clip: true
            model: root.model
            boundsBehavior: Flickable.StopAtBounds
            focus: true
            highlight: Rectangle { radius: Theme.rSm; color: Theme.hoverStrong }
            highlightFollowsCurrentItem: true
            highlightMoveVelocity: -1
            highlightResizeDuration: 0
            Keys.onPressed: (e) => {
                if (Theme.isActivate(e)) { root.pick(list.currentIndex); e.accepted = true }
                else if (e.key === Qt.Key_Tab || e.key === Qt.Key_Backtab) { pop.close(); e.accepted = true }
            }
            delegate: Rectangle {
                width: list.width; height: 32; radius: Theme.rSm
                color: index === root.index && index !== list.currentIndex ? Theme.accentSoft : "transparent"
                Rectangle { visible: index === root.index; width: 3; height: 14; radius: 1.5; color: Theme.accent; anchors.verticalCenter: parent.verticalCenter; x: 2 }
                SText { anchors.verticalCenter: parent.verticalCenter; x: 12; width: parent.width - 20; text: modelData; font.pixelSize: 13 }
                MouseArea { id: dma; anchors.fill: parent; hoverEnabled: true
                    onContainsMouseChanged: if (containsMouse) list.currentIndex = index
                    onClicked: root.pick(index) }
            }
        }
    }
}
