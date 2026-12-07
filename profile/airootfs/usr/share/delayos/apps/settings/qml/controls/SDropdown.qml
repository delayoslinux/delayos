// 하는 일: 설정 앱 전용 고르기 상자예요. 누르면 목록이 펼쳐지고 하나를 고르면 activated 신호를 보내요.
// 부르는 곳: 설정 페이지 Colours, DefaultApps, Display, Installed, Mouse, Personalisation, Power, Sound, Time, Tools (qml/pages/).
import QtQuick
import QtQuick.Controls.Basic as C
import DelayUI
import DelaySys
import "."

// 163x32 field dropdown with a line chevron. model: array of strings.
// The list (Popup + ListView) is made at the first click, not with the page: a page has up to six of these.
// Picking an item never writes `currentIndex` (the page's binding stays): `index` shows the pick until
// `currentIndex` changes; sync() drops a pick the page refused.
Rectangle {
    id: root
    property var model: []
    property int currentIndex: 0
    property int _pend: -2                       // -2: show currentIndex; else the picked index
    readonly property int index: _pend > -2 ? _pend : currentIndex
    property string displayText: (model && index >= 0 && index < model.length) ? model[index] : ""
    readonly property bool opened: pop.item !== null && pop.item.opened
    signal activated(int index)
    // 고른 값은 _pend에 잠깐 보여 주기만 해요. currentIndex는 페이지가 바꿔요 (여기서 직접 쓰면 페이지와의 연결이 끊겨요).
    function sync() { _pend = -2 }
    onCurrentIndexChanged: _pend = -2
    onModelChanged: _pend = -2
    implicitWidth: 163
    implicitHeight: 32
    radius: height / 2
    color: ma.containsMouse ? Qt.lighter(Theme.field, Theme.dark ? 1.14 : 0.98) : Theme.field
    border.width: 1
    border.color: root.opened ? Theme.accentBorder : Theme.fieldBorder
    opacity: enabled ? 1 : 0.45

    SText {
        anchors.left: parent.left; anchors.leftMargin: 11
        anchors.right: chev.left; anchors.rightMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        text: root.displayText
        font.pixelSize: 13
    }
    SIcon { id: chev; name: Qt.resolvedUrl("../glyphs/chevron-down.svg"); size: 11; anchors.right: parent.right; anchors.rightMargin: 11; anchors.verticalCenter: parent.verticalCenter
        rotation: root.opened ? 180 : 0; Behavior on rotation { NumberAnimation { duration: (Theme.ms ? Theme.ms(120) : 120); easing.type: Easing.OutCubic } } }
    MouseArea {
        id: ma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
        onClicked: root.toggleList()
    }
    function toggleList() { pop.active = true; if (pop.item.opened) pop.item.close(); else pop.item.open() }
    function pick(i) { if (i < 0 || !model || i >= model.length) return; root._pend = i; if (pop.item) pop.item.close(); root.activated(i) }
    // keyboard: Tab / ↑ ↓ reach it; Space / Enter open the list (↑ ↓ move, Enter picks, Esc closes);
    // ← → pick the previous / next value without opening it
    activeFocusOnTab: true
    onActiveFocusChanged: Theme.focusRing(root, activeFocus)
    Keys.onPressed: (e) => {
        if (Theme.isActivate(e)) root.toggleList()
        else if (e.key === Qt.Key_Left || e.key === Qt.Key_Right) root.pick(root.index + (e.key === Qt.Key_Right ? 1 : -1))
        else if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) Theme.focusStep(root, e.key === Qt.Key_Down)
        else return
        e.accepted = true
    }

    // 주의(성능): 이걸 바꾸면 느려져요 — 펼쳐지는 목록은 처음 누를 때 만들어요. 한 페이지에 이 상자가 여섯 개까지 있어요.
    Loader {
        id: pop
        active: false
        sourceComponent: C.Popup {
            id: p
            parent: root
            y: root.height + 4
            width: Math.max(root.width, 140)
            padding: 4
            height: Math.min(list.contentHeight + 8, 320)
            focus: true                  // the list takes the keys while it is open; closing gives them back
            background: Rectangle { color: Theme.popupBg; radius: Theme.rMd; border.color: Theme.popupRim; border.width: 1 }
            // visible from the first frame (opacity starts at 0.3), then fades and slides into place
            enter: Transition { ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0.3; to: 1; duration: Theme.popMs; easing.type: Easing.OutCubic }
                NumberAnimation { property: "y"; from: root.height - 2; to: root.height + 4; duration: Theme.popMs; easing.type: Easing.OutCubic } } }
            // closing: fades and lifts back toward the field (opacity and translation)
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
                spacing: 2
                focus: true
                keyNavigationWraps: false
                // one highlight that slides to the row under the pointer or the keys (translation only)
                highlight: Rectangle { radius: Theme.rSm; color: Theme.hoverStrong }
                highlightFollowsCurrentItem: true
                highlightMoveVelocity: -1
                highlightResizeDuration: 0
                Keys.onPressed: (e) => {
                    if (Theme.isActivate(e)) { root.pick(list.currentIndex); e.accepted = true }
                    else if (e.key === Qt.Key_Tab || e.key === Qt.Key_Backtab) { p.close(); e.accepted = true }
                }
                delegate: Rectangle {
                    width: list.width; height: 32; radius: Theme.rSm
                    color: index === root.index && index !== list.currentIndex ? Theme.hover : "transparent"
                    Rectangle { visible: index === root.index; width: 3; height: 14; radius: 1.5; color: Theme.accent; anchors.verticalCenter: parent.verticalCenter; x: 0 }
                    SText { anchors.verticalCenter: parent.verticalCenter; x: 11; width: parent.width - 20; text: modelData; font.pixelSize: 13 }
                    MouseArea { id: dma; anchors.fill: parent; hoverEnabled: true
                        onContainsMouseChanged: if (containsMouse) list.currentIndex = index
                        onClicked: root.pick(index) }
                }
            }
        }
    }
}
