// 하는 일: 설정 › Bluetooth 및 장치 페이지예요. Bluetooth를 켜고 끄고, 장치를 찾아 연결하거나 지워요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 bluetooth 항목(file: "Bluetooth")을 보고 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// Bluetooth 및 장치 (bluetoothctl)
SPage {
    id: pg
    property var st: ({ available: true, powered: false, devices: [] })
    property bool scanning: false
    property string busyMac: ""
    function load() { win.call("sb.bt.state", [], function(r) { if (r && !r.error) pg.st = r }) }
    // 8초 동안 주변 장치를 찾아요. 찾기가 끝나야 답이 오고, 그동안 버튼은 '찾는 중…'으로 보여요.
    function scan() { scanning = true; win.call("sb.bt.scan", [8], function(r) { pg.scanning = false; if (r && !r.error) pg.st = r }) }
    function refresh() { load() }

    SRow {
        key: "bt-power"; icon: "network-bluetooth"; iconColor: "#3D7FE8"
        title: "Bluetooth"
        subtitle: !pg.st.available ? qsTr("Bluetooth 어댑터를 찾지 못했습니다") : pg.st.powered ? qsTr("켜짐 · 다른 장치에서 이 PC를 찾을 수 있습니다") : qsTr("꺼짐")
        enabled: pg.st.available
        SToggle { checked: pg.st.powered
            onToggled: (on) => { pg.st = Object.assign({}, pg.st, { powered: on }); win.call("sb.bt.power", [on], function(r) { if (r && !r.error) pg.st = r; else pg.load() }) } }
    }
    RowLayout {
        Layout.fillWidth: true; Layout.topMargin: 28; Layout.bottomMargin: 8
        SText { role: "header"; text: qsTr("장치"); Layout.fillWidth: true }
        SButton { text: pg.scanning ? qsTr("찾는 중…") : qsTr("장치 추가"); icon: "list-add"; busy: pg.scanning; enabled: pg.st.powered; onClicked: pg.scan() }
    }
    SText { visible: pg.st.devices.length === 0; role: "sub"; text: pg.st.powered ? qsTr("장치가 없습니다. 장치를 페어링 모드로 두고 '장치 추가'를 누르세요.") : qsTr("Bluetooth를 켜면 장치가 표시됩니다."); Layout.bottomMargin: 6 }
    Repeater {
        id: devRep
        model: pg.st.devices
        SRow {
            icon: modelData.icon
            title: modelData.name
            subtitle: (modelData.connected ? qsTr("연결됨") : modelData.paired ? qsTr("페어링됨") : qsTr("사용 가능")) + (modelData.battery ? qsTr(" · 배터리 ") + modelData.battery + "%" : "")
            Row {
                spacing: 8
                SButton {
                    text: modelData.connected ? qsTr("연결 끊기") : qsTr("연결")
                    kind: modelData.connected ? "ghost" : "accent"
                    busy: pg.busyMac === modelData.mac
                    onClicked: {
                        pg.busyMac = modelData.mac
                        var name = modelData.name
                        var wasConn = modelData.connected
                        win.call(modelData.connected ? "sb.bt.disconnect" : "sb.bt.connect", [modelData.mac], function(r) {
                            pg.busyMac = ""
                            // the device wants a PIN / passkey typed or confirmed: the pairing here has no
                            // way to ask for one (it pairs "Just Works" devices); say so instead of a bare failure
                            if (r && r.pin) { pg.pinName = name; pinDlg.open() }
                            else if (r && r.ok === false) win.toast(wasConn ? qsTr("연결을 끊지 못했습니다") : qsTr("연결하지 못했습니다"), "g:cross")
                            pg.load()
                        })
                    }
                }
                SButton { visible: modelData.paired; text: qsTr("제거"); onClicked: win.call("sb.bt.remove", [modelData.mac], function(r) { if (!r || r.error || r.ok === false) win.toast(qsTr("항목을 제거하지 못했습니다"), "g:cross"); pg.load() }) }
            }
        }
    }
    SListIn { repeater: devRep }
    property string pinName: ""
    SDialog {
        id: pinDlg; parent: pg
        title: qsTr("PIN이 필요한 장치입니다")
        text: qsTr("%1 장치는 페어링할 때 PIN이나 암호 키를 입력하거나 확인해야 합니다. Bluetooth 고급 설정의 '장치 추가'에서 연결하세요.").arg(pg.pinName)
        acceptText: qsTr("고급 설정 열기"); rejectText: qsTr("닫기")
        onAccepted: { pinDlg.close(); sys.detach(["kcmshell6", "kcm_bluetooth"]) }
    }
    SHeader { text: qsTr("기타 장치") }
    SRow { icon: "input-mouse"; title: qsTr("마우스 및 터치패드"); subtitle: qsTr("버튼, 포인터 속도, 스크롤"); chevron: true; onClicked: pg.navigate("mouse") }
    SRow { icon: "input-keyboard"; title: qsTr("키보드"); subtitle: qsTr("입력 언어 및 자판 배열"); chevron: true; onClicked: pg.navigate("time#kbd") }
    SRow { icon: "g:gamepad"; title: qsTr("게임 컨트롤러"); subtitle: qsTr("게임패드 및 조이스틱"); chevron: true; onClicked: pg.navigate("gamepads") }
    SRow { icon: "printer"; title: qsTr("프린터 및 스캐너"); chevron: true; onClicked: pg.navigate("printers") }
}
