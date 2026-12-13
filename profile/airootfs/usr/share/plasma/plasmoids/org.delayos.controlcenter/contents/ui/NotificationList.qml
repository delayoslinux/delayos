// 하는 일: 제어 센터 안의 알림 목록이에요 (앱별 묶음, 모두 지우기, 오른쪽으로 밀어서 지우기).
// 부르는 곳: plasmoids/org.delayos.controlcenter/contents/ui/ControlCenter.qml.
import QtQuick
import org.kde.kirigami as Kirigami
import org.kde.notificationmanager as NotificationManager
import DelayUI
import DelayShell

// §6.1 item 6: "알림" + "모두 지우기", groups by app ("N개 모두 표시" / "간단히 보기", ×),
// 322x56 cards, hover ×, swipe right to dismiss (400 ms slide + fade).
Column {
    id: list
    spacing: 6
    visible: history !== null && history.count > 0
    // the model: NotificationManager.Notifications with expired and dismissed ones, grouped by app
    // (made once in main.qml: one created here, with the panel, missed everything that came before)
    property var history: null
    // the stack moves instead of jumping: a new notification fades in from 70 % in its place, the ones
    // below slide down to theirs; when one goes, the rest slide up (translation only)
    add: Transition {
        enabled: Theme.motion > 0
        NumberAnimation { property: "opacity"; from: 0.7; to: 1; duration: Theme.listMs; easing.type: Easing.OutCubic }
    }
    move: Transition {
        enabled: Theme.motion > 0
        NumberAnimation { property: "y"; duration: Theme.listMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeOut }
    }

    // "모두 지우기": the rows slide out to the right one after the other (staggerMs apart, the first at once,
    // so the frame after the click already moves), then the model is cleared in one go. Instant with motion 0.
    property bool clearing: false
    signal clearStarted()
    signal clearAborted()
    function clearAll() {
        if (clearing) return
        if (Theme.motion <= 0 || !history || history.count === 0) { removeAll(); return }
        clearing = true
        clearStarted()
        clearDone.interval = Math.min(history.count, 8) * Theme.ms(24) + Theme.ms(200)
        clearDone.restart()
    }
    Timer {
        id: clearDone
        onTriggered: { list.removeAll(); list.clearing = false; list.clearAborted() }   // rows still there come back
    }
    function removeAll() {
        history.clear(NotificationManager.Notifications.ClearExpired)
        for (let i = history.count - 1; i >= 0; i--) {
            const idx = history.index(i, 0)
            if (!history.data(idx, NotificationManager.Notifications.IsGroupRole))
                history.close(idx)
        }
    }

    Item {
        width: list.width
        height: 28
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: Tr.t("알림")
            font.family: Theme.font
            font.pixelSize: 14
            font.weight: Font.DemiBold
            color: Theme.text1
        }
        Text {
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            text: Tr.t("모두 지우기")
            font.family: Theme.font
            font.pixelSize: 13
            color: clearMouse.containsMouse ? Theme.accent : Theme.text1
            MouseArea { id: clearMouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; onClicked: list.clearAll() }
        }
    }

    Repeater {
        model: history
        delegate: Column {
            id: row
            required property var model
            required property int index
            width: list.width
            spacing: 4
            readonly property bool isGroup: !!model.isGroup
            readonly property bool inGroup: !!model.isInGroup
            readonly property string appName: model.applicationName || Tr.t("기타 알림")

            transform: Translate { id: away }
            Connections {
                target: list
                function onClearStarted() { awayAnim.start() }
                function onClearAborted() { awayAnim.stop(); away.x = 0; row.opacity = 1 }
            }
            SequentialAnimation {
                id: awayAnim
                PauseAnimation { duration: Math.max(0, Math.min(row.index, 8)) * Theme.ms(24) }   // (index is -1 while a row is removed)
                ParallelAnimation {
                    NumberAnimation { target: away; property: "x"; to: row.width * 0.7; duration: Theme.ms(200); easing.type: Easing.OutCubic }
                    NumberAnimation { target: row; property: "opacity"; to: 0; duration: Theme.ms(200); easing.type: Easing.OutCubic }
                }
            }

            // group header (also above a single, ungrouped notification)
            Item {
                visible: row.isGroup || !row.inGroup
                width: parent.width
                height: 22
                Text {
                    width: parent.width - hdrRight.width - 14       // a long app name is cut, not drawn under the buttons
                    elide: Text.ElideRight
                    x: 3
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.appName
                    font.family: Theme.font
                    font.pixelSize: 12
                    color: Theme.text2
                }
                Row {
                    id: hdrRight
                    anchors.right: parent.right
                    anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    Text {
                        visible: row.isGroup && (row.model.groupChildrenCount || 0) > 1
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.model.isGroupExpanded ? Tr.t("간단히 보기") : Tr.t("%1개 모두 표시").replace("%1", row.model.groupChildrenCount)
                        font.family: Theme.font
                        font.pixelSize: 12
                        color: Theme.text2
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -4
                            onClicked: history.setData(history.index(row.index, 0), !row.model.isGroupExpanded,
                                                       NotificationManager.Notifications.IsGroupExpandedRole)
                        }
                    }
                    Glyph {
                        name: "x"
                        size: 12
                        color: Theme.text2
                        anchors.verticalCenter: parent.verticalCenter
                        MouseArea { anchors.fill: parent; anchors.margins: -6; onClicked: history.close(history.index(row.index, 0)) }
                    }
                }
            }

            // card
            Item {
                id: cardBox
                visible: !row.isGroup
                width: parent.width
                height: 56
                clip: false
                Rectangle {
                    id: card
                    width: parent.width
                    height: parent.height
                    radius: Theme.rMd
                    color: Theme.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(1, 1, 1, 0.75)
                    border.width: 1
                    border.color: Qt.rgba(1, 1, 1, Theme.dark ? 0.06 : 0.3)
                    opacity: 1 - Math.max(0, x) / (parent.width * 1.2)

                    Rectangle {
                        id: iconTile
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: 28
                        height: 28
                        radius: Theme.rSm
                        color: Qt.rgba(1, 1, 1, 0.08)
                        Kirigami.Icon {
                            anchors.centerIn: parent
                            width: 18
                            height: 18
                            visible: !!(row.model.applicationIconName || row.model.iconName)
                            source: row.model.iconName || row.model.applicationIconName || ""
                        }
                        Glyph {
                            anchors.centerIn: parent
                            visible: !(row.model.applicationIconName || row.model.iconName)
                            name: "bell"
                            size: 14
                            color: Theme.text2
                        }
                    }
                    Column {
                        anchors.left: iconTile.right
                        anchors.leftMargin: 12
                        anchors.right: parent.right
                        anchors.rightMargin: 26
                        anchors.verticalCenter: parent.verticalCenter
                        Text {
                            width: parent.width
                            text: row.model.summary || ""
                            elide: Text.ElideRight
                            font.family: Theme.font
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            color: Theme.text1
                            textFormat: Text.PlainText
                        }
                        Text {
                            width: parent.width
                            visible: text !== ""
                            text: String(row.model.body || "").replace(/<[^>]*>/g, "").replace(/\n/g, " ")
                            elide: Text.ElideRight
                            font.family: Theme.font
                            font.pixelSize: 12
                            color: Theme.text2
                            textFormat: Text.PlainText
                        }
                    }
                    Glyph {
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        y: 8
                        name: "x"
                        size: 12
                        color: Theme.text2
                        visible: cardHover.hovered
                        MouseArea { anchors.fill: parent; anchors.margins: -5; onClicked: history.close(history.index(row.index, 0)) }
                    }
                    HoverHandler { id: cardHover }
                    TapHandler {
                        onTapped: history.invokeDefaultAction(history.index(row.index, 0), NotificationManager.Notifications.Close)
                    }
                    DragHandler {
                        id: swipe
                        xAxis.enabled: true
                        xAxis.minimum: 0
                        yAxis.enabled: false
                        onActiveChanged: {
                            if (active) return
                            if (card.x > card.width * 0.3) slideOut.start()
                            else back.start()
                        }
                    }
                    NumberAnimation on x { id: back; running: false; to: 0; duration: Theme.ms(150); easing.type: Easing.OutCubic }
                    SequentialAnimation {
                        id: slideOut
                        NumberAnimation { target: card; property: "x"; to: card.width + 20; duration: Theme.ms(400); easing.type: Easing.OutCubic }
                        ScriptAction { script: history.close(history.index(row.index, 0)) }
                    }
                }
            }
        }
    }
}
