import QtQuick
import QtQuick.Templates as T
import DelayUI

// 성능: left list with sparklines (CPU, 메모리, 디스크, 이더넷/Wi-Fi, GPU), right big graph + details.
Item {
    id: page
    property string cur: "cpu"
    readonly property var items: backend.perf || []
    readonly property var item: {
        for (const it of items) if (it.key === cur) return it
        return items.length ? items[0] : null
    }
    // CPU / 메모리 / 디스크 … switch: the new graph and figures are there in the first frame and settle in
    // (opacity + a few px of translation of the detail pane, nothing is laid out again)
    onCurChanged: if (Theme.motion > 0) { detailIn.stop(); detail.opacity = 0.35; detailShift.x = 8; Theme.startAfterFrame(detail, detailIn) }
    ParallelAnimation {
        id: detailIn
        NumberAnimation { target: detail; property: "opacity"; to: 1; duration: Theme.swapMs; easing.type: Easing.OutCubic }
        NumberAnimation { target: detailShift; property: "x"; to: 0; duration: Theme.swapMs; easing.type: Easing.OutCubic }
    }

    Text {
        x: 14; y: 14
        text: "성능"
        font.family: Theme.font; font.pixelSize: 16; font.weight: Font.DemiBold
        color: Theme.text1
    }

    ListView {
        id: side
        y: 48
        x: 8
        width: 230
        height: parent.height - y - 8
        clip: true
        spacing: 4
        // the model is the item count and each delegate looks its item up: backend.perf is a new array at every
        // refresh, and using it as the model rebuilt every delegate (and its graph canvas) once a second
        model: page.items.length
        T.ScrollBar.vertical: TScrollBar {}
        delegate: Rectangle {
            id: d
            required property int index
            readonly property var modelData: page.items[index] || ({ key: "", title: "", sub: "", hist: [], max: 100 })
            readonly property bool sel: page.cur === modelData.key || (!page.item && false)
            width: ListView.view.width - 6
            height: 66
            radius: Theme.rSm
            color: sel ? Theme.accentSoft : dma.containsMouse ? Theme.hover : "transparent"
            Rectangle { visible: d.sel; width: 3; height: 18; radius: 1.5; anchors.verticalCenter: parent.verticalCenter; color: Theme.accent }
            Rectangle {
                x: 10; anchors.verticalCenter: parent.verticalCenter
                width: 70; height: 46; radius: Theme.rXs
                color: Theme.windowBg
                border.width: 1; border.color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.5)
                Graph { anchors.fill: parent; anchors.margins: 1; values: d.modelData.hist; maxValue: d.modelData.max }
            }
            Column {
                x: 92; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 98
                Text { width: parent.width; text: d.modelData.title; font.family: Theme.font; font.pixelSize: 13; font.weight: Font.DemiBold; color: Theme.text1; elide: Text.ElideRight }
                Text { width: parent.width; text: d.modelData.sub; font.family: Theme.font; font.pixelSize: 11; color: Theme.text2; elide: Text.ElideRight; maximumLineCount: 2 }
            }
            MouseArea { id: dma; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, dma); anchors.fill: parent; hoverEnabled: true; onClicked: page.cur = d.modelData.key }
        }
    }

    Item {
        id: detail
        visible: !!page.item
        transform: Translate { id: detailShift; x: 0 }
        anchors.left: side.right
        anchors.leftMargin: 18
        anchors.right: parent.right
        anchors.rightMargin: 18
        y: 48
        height: parent.height - y - 12

        Text {
            id: bigTitle
            text: page.item ? page.item.title : ""
            font.family: Theme.font; font.pixelSize: 24; font.weight: Font.DemiBold; color: Theme.text1
        }
        Text {
            anchors.right: parent.right
            anchors.baseline: bigTitle.baseline
            width: parent.width - bigTitle.width - 20
            horizontalAlignment: Text.AlignRight
            text: page.item ? page.item.model : ""
            font.family: Theme.font; font.pixelSize: 13; color: Theme.text1
            elide: Text.ElideLeft
        }
        Text {
            id: lbl
            y: bigTitle.height + 10
            text: page.item && page.item.key === "cpu" ? "60초 동안의 사용률(%)" : page.item && page.item.key === "mem" ? "메모리 사용량" : "60초"
            font.family: Theme.font; font.pixelSize: 11; color: Theme.text2
        }
        Text {
            anchors.right: parent.right; anchors.top: lbl.top
            text: page.item && page.item.max > 0 ? "100%" : ""
            font.family: Theme.font; font.pixelSize: 11; color: Theme.text2
        }
        Rectangle {
            id: frame
            y: lbl.y + lbl.height + 4
            width: parent.width
            height: Math.max(140, parent.height - y - Math.max(kv.height, info.height) - 24)
            color: Theme.windowBg
            border.width: 1
            border.color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.55)
            Graph { anchors.fill: parent; anchors.margins: 1; grid: true; values: page.item ? page.item.hist : []; maxValue: page.item ? page.item.max : 100 }
        }
        Grid {
            id: kv
            anchors.top: frame.bottom
            anchors.topMargin: 16
            // live figures (left, large) next to the fixed facts (right, small), as Windows lays them out
            width: hasInfo ? parent.width * 0.5 : parent.width
            readonly property bool hasInfo: !!(page.item && page.item.info && page.item.info.length)
            columns: hasInfo ? 2 : 3
            columnSpacing: 28
            rowSpacing: 10
            Repeater {
                model: page.item ? page.item.kv.length : 0
                delegate: Column {
                    required property int index
                    readonly property var modelData: (page.item && page.item.kv[index]) || ["", ""]
                    width: Math.max(implicitWidth, kv.hasInfo ? 110 : 0)
                    Text { text: modelData[0]; font.family: Theme.font; font.pixelSize: 11; color: Theme.text2 }
                    Text { text: modelData[1]; font.family: Theme.font; font.pixelSize: 17; font.weight: Font.DemiBold; color: Theme.text1 }
                }
            }
        }
        Grid {
            id: info
            visible: kv.hasInfo
            anchors.top: frame.bottom
            anchors.topMargin: 16
            anchors.left: kv.right
            anchors.leftMargin: 12
            anchors.right: parent.right
            columns: 2
            columnSpacing: 16
            rowSpacing: 5
            Repeater {
                model: kv.hasInfo ? page.item.info.length * 2 : 0
                delegate: Text {
                    required property int index
                    readonly property var pair: (page.item && page.item.info && page.item.info[index >> 1]) || ["", ""]
                    width: (index & 1) ? info.width - 120 - info.columnSpacing : 120
                    text: pair[index & 1] || ""
                    elide: Text.ElideRight
                    font.family: Theme.font; font.pixelSize: 12
                    color: (index & 1) ? Theme.text1 : Theme.text2
                }
            }
        }
    }
}
