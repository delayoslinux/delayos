// 하는 일: 설정 › Bluetooth 및 장치 › 게임 컨트롤러 페이지예요. 연결된 게임패드·조이스틱과 배터리를 보여 주고,
// 고른 컨트롤러의 스틱·트리거(막대)와 버튼(불 켜지는 칸)을 바로 시험해요. (12-10: KDE의 kcm_gamecontroller 창 대신)
// 부르는 곳: Bluetooth 페이지의 "게임 컨트롤러" (registry.js의 gamepads).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

SPage {
    id: pg
    property var pads: []
    property string sel: ""             // jsN under test
    property var live: ({ axes: [], buttons: [], axisNames: [], buttonNames: [] })
    property bool polling: false
    readonly property bool shown: pg.visible && Qt.application.state === Qt.ApplicationActive

    function load() {
        win.call("sb.gamepad.devices", [], function(r) {
            if (!r || r.error) return
            pg.pads = r
            var still = r.some(function(p) { return p.js === pg.sel })
            if (!still || (pg.sel !== "" && pg.live.error === "gone")) pg.select(still ? pg.sel : (r.length ? r[0].js : ""))   // (an unplugged one that is back: read it again)
        })
    }
    function refresh() { load() }
    function select(js) {
        sel = js
        live = { axes: [], buttons: [], axisNames: [], buttonNames: [] }
        if (js) win.call("sb.gamepad.start", [js]); else win.call("sb.gamepad.stop", [])
    }
    function poll() {
        if (polling || !sel) return
        polling = true
        var js = sel
        win.call("sb.gamepad.poll", [js], function(r) {
            pg.polling = false
            if (!r || js !== pg.sel) return
            if (r.error) { if (r.running !== undefined) pg.live = r; return }               // could not open / unplugged (a bridge error has no "running")
            if (!r.running) { if (pg.shown) win.call("sb.gamepad.start", [js]); return }   // reader timed out: open it again
            pg.live = r
        })
    }
    function padText(p) {
        var t = p.bus === "usb" ? qsTr("USB") : p.bus === "bluetooth" ? "Bluetooth" : qsTr("연결됨")
        if (p.battery) {
            if (p.battery.percent !== null && p.battery.percent !== undefined) t += " · " + qsTr("배터리 %1%").arg(p.battery.percent)
            else if (p.battery.level && p.battery.level !== "Unknown") t += " · " + qsTr("배터리 %1").arg(
                ({ Critical: qsTr("매우 부족"), Low: qsTr("부족"), Normal: qsTr("보통"), High: qsTr("많음"), Full: qsTr("가득 참") })[p.battery.level] || p.battery.level)
            if (p.battery.charging) t += " · " + qsTr("충전 중")
        }
        return t
    }
    // stop reading the device as soon as the page is hidden; start again when it comes back
    onShownChanged: {
        if (shown) { if (sel) win.call("sb.gamepad.start", [sel]) }
        else win.call("sb.gamepad.stop", [])
    }
    Component.onDestruction: win.call("sb.gamepad.stop", [])
    Timer { interval: 2000; repeat: true; running: pg.shown; onTriggered: pg.load() }        // plugged in / out
    Timer { interval: 50; repeat: true; running: pg.shown && pg.sel !== "" && !pg.live.error; onTriggered: pg.poll() }     // (stops when the reader reports an error: 20 polls a second, each logged, for nothing)

    SText {
        visible: pg.pads.length === 0; role: "sub"; Layout.fillWidth: true; wrapMode: Text.Wrap; Layout.bottomMargin: 6
        text: qsTr("연결된 게임 컨트롤러가 없습니다. USB로 연결하거나 Bluetooth 페이지에서 페어링하세요.")
    }
    Repeater {
        id: padRep
        model: pg.pads
        SRow {
            required property var modelData
            icon: "g:gamepad"; title: modelData.name; subtitle: pg.padText(modelData)
            clickable: true; onClicked: pg.select(modelData.js)
            SButton { text: pg.sel === modelData.js ? qsTr("시험 중") : qsTr("시험"); kind: pg.sel === modelData.js ? "accent" : "ghost"; onClicked: pg.select(modelData.js) }
        }
    }
    SListIn { repeater: padRep }

    SHeader { visible: pg.sel !== ""; text: qsTr("시험") }
    Rectangle {
        visible: pg.sel !== ""
        Layout.fillWidth: true
        implicitHeight: testCol.implicitHeight + 32
        radius: Theme.rMd
        color: Theme.card
        border.width: 1
        border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.035) : "#E9E9EC"
        ColumnLayout {
            id: testCol
            x: 16; y: 16; width: parent.width - 32
            spacing: 8
            SText { role: "sub"; Layout.fillWidth: true; wrapMode: Text.Wrap
                text: pg.live.error === "open" ? qsTr("이 컨트롤러를 열 수 없습니다. 다시 연결해 보세요.")
                    : qsTr("스틱과 트리거를 움직이고 버튼을 눌러 보세요.") }
            Repeater {
                model: pg.live.axes.length
                RowLayout {
                    required property int index
                    readonly property real val: pg.live.axes[index] || 0
                    Layout.fillWidth: true; spacing: 12
                    SText { text: pg.live.axisNames[index] || ("Axis " + index); role: "sub"; Layout.preferredWidth: 80 }
                    Rectangle {
                        id: track
                        Layout.fillWidth: true; implicitHeight: 8; radius: 4
                        color: Theme.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.07)
                        Rectangle {          // fill from the centre towards the value
                            x: track.width / 2 + Math.min(0, parent.parent.val) * track.width / 2
                            width: Math.abs(parent.parent.val) * track.width / 2
                            height: parent.height; radius: 4; color: Theme.accent
                        }
                        Rectangle { x: track.width / 2 - 0.5; width: 1; height: parent.height; color: Theme.text3 }
                    }
                    SText { text: (val >= 0 ? " " : "") + val.toFixed(2); role: "sub"; font.family: "monospace"; Layout.preferredWidth: 48; horizontalAlignment: Text.AlignRight }
                }
            }
            Flow {
                Layout.fillWidth: true; Layout.topMargin: 4; spacing: 6
                Repeater {
                    model: pg.live.buttons.length
                    Rectangle {
                        required property int index
                        readonly property bool on: !!pg.live.buttons[index]
                        width: Math.max(40, lbl.implicitWidth + 18); height: 28; radius: 6
                        color: on ? Theme.accent : (Theme.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.05))
                        SText { id: lbl; anchors.centerIn: parent; text: pg.live.buttonNames[index] || ("#" + (index + 1))
                            color: parent.on ? Theme.textOnAccent : Theme.text1; font.pixelSize: 12 }
                    }
                }
            }
        }
    }
}
