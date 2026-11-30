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
        onClicked: { pop.active = true; if (pop.item.opened) pop.item.close(); else pop.item.open() }
    }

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
            background: Rectangle { color: Theme.popupBg; radius: Theme.rMd; border.color: Theme.popupRim; border.width: 1 }
            // visible from the first frame (opacity starts at 0.3), then fades and slides into place
            enter: Transition { ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0.3; to: 1; duration: Theme.popMs; easing.type: Easing.OutCubic }
                NumberAnimation { property: "y"; from: root.height - 2; to: root.height + 4; duration: Theme.popMs; easing.type: Easing.OutCubic } } }
            exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Theme.closeMs } }
            onOpened: list.positionViewAtIndex(Math.max(0, root.index), ListView.Contain)
            ListView {
                id: list
                anchors.fill: parent
                clip: true
                model: root.model
                boundsBehavior: Flickable.StopAtBounds
                spacing: 2
                delegate: Rectangle {
                    width: list.width; height: 32; radius: Theme.rSm
                    color: dma.containsMouse ? Theme.hoverStrong : (index === root.index ? Theme.hover : "transparent")
                    Rectangle { visible: index === root.index; width: 3; height: 14; radius: 1.5; color: Theme.accent; anchors.verticalCenter: parent.verticalCenter; x: 0 }
                    SText { anchors.verticalCenter: parent.verticalCenter; x: 11; width: parent.width - 20; text: modelData; font.pixelSize: 13 }
                    MouseArea { id: dma; anchors.fill: parent; hoverEnabled: true
                        onClicked: { root._pend = index; p.close(); root.activated(index) } }
                }
            }
        }
    }
}
