// 하는 일: 왼쪽 사이드바예요. 홈, 고정한 폴더, 즐겨찾기, 드라이브, 휴지통으로 가는 목록이고 끌어다 놓기도 받아요.
// 부르는 곳: files/qml/Main.qml (Sidebar { id: side }).
import QtQuick
import QtQuick.Templates as T
import DelayUI

// Files sidebar (220 px): 홈 · 고정됨 (drop a folder on empty space to pin) · 즐겨찾기 · 드라이브 · 휴지통.
// Places, pins, drives and the trash are drop targets (move / copy / delete); they open when a drag rests on them.
Item {
    id: sb
    property string current: ""
    property var ctl: null                 // the window (drop handling, see DropTarget)
    signal navigate(string path)
    signal contextFor(string path, bool pinned)

    property var pins: backend.pinned()
    Connections { target: backend; function onPinnedChanged() { sb.pins = backend.pinned() } }
    // (backend.viewRev, 값): viewRev 가 바뀌면(복사·삭제가 끝난 뒤) 남은 공간을 다시 읽어요
    readonly property var drv: (backend.viewRev, backend.drive())

    DropArea {       // empty sidebar space: drop a folder to pin it (the items above it take drops for themselves)
        id: drop
        anchors.fill: parent
        keys: ["text/uri-list"]
        onDropped: (d) => {
            for (const u of d.urls) backend.pin(backend.localPath(u.toString()))
            d.accept(Qt.LinkAction)
        }
    }

    Flickable {
        anchors.fill: parent
        contentHeight: col.height + 16
        clip: true
        T.ScrollBar.vertical: TScrollBar {}
        Column {
            id: col
            x: 8
            width: parent.width - 16
            spacing: 2
            Item { width: 1; height: 6 }
            TNavItem {
                width: parent.width
                text: qsTr("홈"); iconName: "home"; iconColor: Theme.text1
                selected: sb.current === "home:"
                onClicked: sb.navigate("home:")
            }

            // ---- 고정됨 ----
            TSectionHeader { visible: sb.pins.length > 0; text: qsTr("고정됨"); small: true; x: 8; width: parent.width - 8 }
            Repeater {
                model: sb.pins
                delegate: TNavItem {
                    required property var modelData
                    width: col.width
                    text: modelData.name
                    iconSource: Qt.resolvedUrl("folder.svg")
                    selected: sb.current === modelData.path
                    onClicked: sb.navigate(modelData.path)
                    onRightClicked: sb.contextFor(modelData.path, true)
                    DropTarget { anchors.fill: parent; ctl: sb.ctl; target: modelData.path; springLoaded: sb.current !== modelData.path; onSprung: sb.navigate(modelData.path) }
                }
            }
            // ---- 즐겨찾기 ----
            TSectionHeader { text: qsTr("즐겨찾기"); small: true; x: 8; width: parent.width - 8 }
            Repeater {
                model: backend.places()
                delegate: TNavItem {
                    required property var modelData
                    width: col.width
                    text: modelData.name
                    iconSource: Qt.resolvedUrl("folder.svg")
                    selected: sb.current === modelData.path
                    onClicked: sb.navigate(modelData.path)
                    onRightClicked: sb.contextFor(modelData.path, false)
                    DropTarget { anchors.fill: parent; ctl: sb.ctl; target: modelData.path; springLoaded: sb.current !== modelData.path; onSprung: sb.navigate(modelData.path) }
                }
            }

            // ---- 드라이브 ----
            TSectionHeader { text: qsTr("드라이브"); small: true; x: 8; width: parent.width - 8 }
            T.ItemDelegate {
                id: pc
                width: parent.width
                height: 50
                hoverEnabled: true
                onClicked: sb.navigate("/")
                TapHandler { acceptedButtons: Qt.RightButton; onTapped: sb.ctl.driveContext("/") }
                DropTarget { anchors.fill: parent; ctl: sb.ctl; target: "/"; springLoaded: sb.current !== "/"; onSprung: sb.navigate("/") }
                background: Rectangle { radius: Theme.rSm; color: sb.current === "/" ? Theme.accentSoft : pc.hovered ? Theme.hover : "transparent" }
                contentItem: Item {
                    TIcon { x: 2; y: 8; name: "drive"; size: 16; color: Theme.text2 }
                    Column {
                        x: 28; y: 6
                        width: parent.width - 34
                        spacing: 4
                        Text { text: qsTr("이 컴퓨터"); font.family: Theme.font; font.pixelSize: 13; color: Theme.text1 }
                        Rectangle {
                            width: parent.width; height: 4; radius: 2; color: Theme.sliderTrack
                            Rectangle { width: parent.width * sb.drv.used; height: 4; radius: 2; color: Theme.accent }
                        }
                        Text { text: sb.drv.text || ""; font.family: Theme.font; font.pixelSize: 11; color: Theme.text2 }
                    }
                }
            }
            Repeater {
                model: backend.driveList          // follows plugging in, mounting and 꺼내기 (Backend._drv_poll)
                delegate: TNavItem {
                    required property var modelData
                    width: col.width
                    text: modelData.name
                    iconName: "drive"
                    opacity: modelData.mounted ? 1 : 0.6
                    selected: modelData.mounted && sb.current === modelData.path
                    // not mounted yet (plugged in before login, or after 꺼내기): a click mounts it first
                    onClicked: sb.ctl.openDrive(modelData)
                    onRightClicked: if (modelData.mounted) sb.ctl.driveContext(modelData.path)
                    DropTarget { anchors.fill: parent; ctl: sb.ctl; target: modelData.path; enabled: modelData.mounted; springLoaded: sb.current !== modelData.path; onSprung: sb.navigate(modelData.path) }
                }
            }
            Item { width: 1; height: 8 }
            TNavItem {
                width: parent.width
                text: qsTr("휴지통"); iconName: "trash"; iconColor: Theme.text1
                selected: sb.current === trashUrl
                onClicked: sb.navigate(trashUrl)
                DropTarget { anchors.fill: parent; ctl: sb.ctl; target: trashUrl }
            }
        }
    }

    Rectangle {      // pin hint while a drag is over empty sidebar space; fixed at the bottom so no item moves under the pointer
        id: dropBox
        visible: drop.containsDrag
        x: 8
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 8
        width: parent.width - 16; height: 40; radius: Theme.rSm
        color: Theme.dark ? "#1B2340" : "#E9EDFF"
        Canvas {      // dashed accent border
            anchors.fill: parent
            onPaint: {
                const c = getContext("2d"); c.reset()
                c.strokeStyle = Theme.accent; c.lineWidth = 1.2; c.setLineDash([4, 3])
                c.beginPath(); c.roundedRect(0.5, 0.5, width - 1, height - 1, 6, 6); c.stroke()
            }
        }
        Text { anchors.centerIn: parent; text: qsTr("폴더를 여기에 놓아 고정하세요"); font.family: Theme.font; font.pixelSize: 12; color: Theme.accentText }
    }
}
