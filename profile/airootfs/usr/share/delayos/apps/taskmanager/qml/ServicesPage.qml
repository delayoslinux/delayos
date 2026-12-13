// 하는 일: 서비스 페이지예요. 시스템 서비스 목록(이름, 설명, 상태)을 보여 주고 시작·중지·다시 시작을 해요 (암호 창이 떠요).
// 부르는 곳: taskmanager/qml/Main.qml (Component servicesPage → pageLoader).
import QtQuick
import QtQuick.Templates as T
import DelayUI

// 서비스: systemd system services (이름, 설명, 상태); start/stop/restart via pkexec.
Item {
    id: page
    property var rows: []
    property string sel: ""
    // 주의(성능): 이걸 바꾸면 느려져요 — 목록은 뒤에서 읽고(loadServices) 다 되면 servicesChanged 로 받아요. 여기서 바로 기다리면 클릭이 0.2초까지 멈춰요
    // systemctl is asked in the background (30 to 200 ms): the page shows the list read last at once and
    // swaps in the fresh one when it arrives, instead of holding the click on "서비스" until systemctl answers
    function reload() { backend.loadServices() }
    Connections { target: backend; function onServicesChanged() {
        const first = page.rows.length === 0
        page.rows = backend.services()
        // the first list (no list read before) rises in as a whole; later refreshes change in place
        if (first && page.rows.length && Theme.motion > 0) listIn.restart()
    } }
    ParallelAnimation {
        id: listIn
        NumberAnimation { target: list; property: "opacity"; from: 0.35; to: 1; duration: Theme.listMs; easing.type: Easing.OutCubic }
        NumberAnimation { target: listShift; property: "y"; from: 8; to: 0; duration: Theme.listMs; easing.type: Easing.OutCubic }
    }
    Component.onCompleted: { rows = backend.services(); reload() }

    Text { x: 14; y: 14; text: qsTr("서비스"); font.family: Theme.font; font.pixelSize: 16; font.weight: Font.DemiBold; color: Theme.text1 }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 10; y: 8
        spacing: 2
        TButton { variant: "ghost"; iconName: "play"; text: qsTr("시작"); font.weight: Font.Normal; fontSize: 12; enabled: page.sel !== ""; onClicked: { backend.serviceAction(page.sel, "start"); reloadLater.start() } }
        TButton { variant: "ghost"; iconName: "ban"; text: qsTr("중지"); font.weight: Font.Normal; fontSize: 12; enabled: page.sel !== ""; onClicked: { backend.serviceAction(page.sel, "stop"); reloadLater.start() } }
        TButton { variant: "ghost"; iconName: "refresh"; text: qsTr("다시 시작"); font.weight: Font.Normal; fontSize: 12; enabled: page.sel !== ""; onClicked: { backend.serviceAction(page.sel, "restart"); reloadLater.start() } }
        TIconButton { iconName: "refresh"; tip: qsTr("새로 고침"); onClicked: page.reload() }
    }
    Timer { id: reloadLater; interval: 2500; onTriggered: page.reload() }

    Row {
        id: head
        y: 44; height: 36
        Repeater {
            model: [[qsTr("이름"), 240], [qsTr("설명"), Math.max(200, page.width - 360)], [qsTr("상태"), 120]]
            delegate: Item {
                required property var modelData
                required property int index
                width: modelData[1]; height: 36
                Rectangle { visible: index > 0; width: 1; height: 22; anchors.verticalCenter: parent.verticalCenter; color: Theme.divider }
                Text { x: 10; anchors.verticalCenter: parent.verticalCenter; text: modelData[0]; font.family: Theme.font; font.pixelSize: 11; color: Theme.text2 }
            }
        }
    }
    Rectangle { y: head.y + head.height; width: parent.width; height: 1; color: Theme.divider }
    ListView {
        id: list
        transform: Translate { id: listShift; y: 0 }
        anchors.top: head.bottom; anchors.topMargin: 2; anchors.bottom: parent.bottom
        width: parent.width
        clip: true
        model: page.rows
        reuseItems: true
        T.ScrollBar.vertical: TScrollBar {}
        delegate: Item {
            id: r
            required property var modelData
            width: ListView.view.width; height: 30
            Rectangle { anchors.fill: parent; anchors.leftMargin: 4; anchors.rightMargin: 4; radius: Theme.rXs
                        color: page.sel === r.modelData.unit ? Theme.accentSoft : ma.containsMouse ? Theme.hover : "transparent" }
            Row {
                height: parent.height
                Text { width: 240; leftPadding: 12; anchors.verticalCenter: parent.verticalCenter; text: r.modelData.name; font.family: Theme.font; font.pixelSize: 12; color: Theme.text1; elide: Text.ElideRight }
                Text { width: Math.max(200, page.width - 360); leftPadding: 10; anchors.verticalCenter: parent.verticalCenter; text: r.modelData.desc; font.family: Theme.font; font.pixelSize: 12; color: Theme.text2; elide: Text.ElideRight }
                Text { width: 120; leftPadding: 10; anchors.verticalCenter: parent.verticalCenter; text: r.modelData.state; font.family: Theme.font; font.pixelSize: 12; color: r.modelData.running ? Theme.text1 : Theme.text3 }
            }
            MouseArea { id: ma; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, ma); anchors.fill: parent; hoverEnabled: true; onClicked: page.sel = r.modelData.unit }
        }
    }
}
