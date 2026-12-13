// 하는 일: 네트워크 페이지예요. Wi-Fi 목록과 연결, 이더넷, 비행기 모드, VPN, 방화벽 스위치를 보여 줘요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 file: "Network"를 보고 pages/Network.qml을 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// 네트워크 및 인터넷 (nmcli)
SPage {
    id: pg
    property var st: ({ devices: [], vpns: [], wifiOn: false, hasWifi: false })
    property var nets: []
    property bool scanning: false
    property string busySsid: ""
    property var target: null
    // DelayOS firewall (delay-firewall.service): state from sb.net.state, the switch is
    // pkexec delay-sys-helper tools-service delay-firewall on|off (polkit: org.delayos.syshelper.tools-service)
    readonly property var fw: st.firewall || ({ installed: false, on: false, other: "", bootOff: false, rules: 0 })
    property bool fwBusy: false
    property bool fwWant: false
    function setFirewall(on) {
        if (fwBusy) return
        fwBusy = true; fwWant = on
        sys.spawn("net-firewall", ["pkexec", sys.helper(), "tools-service", "delay-firewall", on ? "on" : "off"])
    }
    Connections {
        target: sys
        function onProcDone(id, code) {
            if (id !== "net-firewall") return
            pg.fwBusy = false
            if (code === 0) win.toast(pg.fwWant ? qsTr("방화벽을 켰습니다") : qsTr("방화벽을 껐습니다"))
            else if (code !== 126 && code !== 127) win.toast(qsTr("방화벽 설정을 바꾸지 못했습니다"), "g:cross")      // 126/127: the password prompt was cancelled
            pg.load()
        }
    }
    // 상태를 먼저 받고, Wi-Fi가 켜져 있을 때만 이어서 주변 네트워크 목록을 불러와요 (순서가 중요해요).
    function load() {
        win.call("sb.net.state", [], function(r) {
            if (r && !r.error) { pg.st = r; fwToggle.sync(); if (r.hasWifi && r.wifiOn) pg.scan(false) }
        })
    }
    function scan(re) { scanning = true; win.call("sb.net.wifi_list", [re], function(r) { pg.scanning = false; if (Array.isArray(r)) pg.nets = r }) }
    // 암호 없이 먼저 연결해 보고, 실패했는데 보안 네트워크면 그때 암호 창을 띄워요.
    function connect(n, pw) {
        busySsid = n.ssid
        win.call("sb.net.connect", [n.ssid, pw || ""], function(r) {
            pg.busySsid = ""
            if (r && r.ok) { win.toast(qsTr("%1에 연결했습니다").arg(n.ssid)); pwDlg.close() }
            else if (n.secure && !pw) { pg.target = n; pwField.text = ""; pwDlg.open() }
            else win.toast(qsTr("연결하지 못했습니다"), "g:cross")
            pg.load()
        })
    }
    readonly property string connText: {
        var a = st.active
        if (!a) return qsTr("연결되지 않음")
        return (a.type === "wifi" ? "Wi-Fi" : qsTr("이더넷")) + " · " + a.conn + (st.connectivity === "full" ? qsTr(" · 인터넷에 연결됨") : qsTr(" · 인터넷 없음"))
    }
    function refresh() { load() }

    // status card
    Rectangle {
        Layout.fillWidth: true; Layout.preferredHeight: 92; Layout.bottomMargin: 8
        radius: Theme.rMd; color: Theme.card; border.width: 1; border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.035) : "#E9E9EC"
        RowLayout {
            anchors.fill: parent; anchors.margins: 18; spacing: 16
            // the link in use: Wi-Fi waves, or the wired-port glyph for 이더넷 (also when nothing is connected
            // on a PC without a Wi-Fi adapter)
            Image { Layout.preferredWidth: 40; Layout.preferredHeight: 40; sourceSize: Qt.size(80, 80); opacity: pg.st.active ? 1 : 0.4
                source: (pg.st.active ? pg.st.active.type === "wifi" : pg.st.hasWifi) ? win.navIcon("network") : win.glyph("nav-network-wired") }
            ColumnLayout { id: connInfo; spacing: 2; Layout.fillWidth: true; transform: Translate { id: connShift }
                SText { text: pg.st.active ? pg.st.active.conn : qsTr("연결 안 됨"); font.pixelSize: 17; font.weight: Font.DemiBold }
                SText { text: pg.connText + (pg.st.ip ? "  ·  IP " + pg.st.ip : ""); role: "sub"; font.pixelSize: 12 } }
            // connected / disconnected / another network: the card's text fades up in place
            SSwapIn { target: connInfo; shift: connShift; value: pg.connText }
            SButton { text: qsTr("속성"); visible: !!pg.st.active; onClicked: pg.navigate("netprops") }
        }
    }

    SRow {
        key: "wifi"; icon: "network-wireless"; iconColor: "#3AA8E0"; title: "Wi-Fi"
        subtitle: !pg.st.hasWifi ? qsTr("Wi-Fi 어댑터가 없습니다") : pg.st.wifiOn ? qsTr("사용 가능한 네트워크 표시") : qsTr("꺼짐")
        enabled: pg.st.hasWifi
        Row { spacing: 10
            SButton { visible: pg.st.hasWifi && pg.st.wifiOn; text: qsTr("새로 고침"); icon: "view-refresh"; busy: pg.scanning; onClicked: pg.scan(true) }
            SToggle { anchors.verticalCenter: parent.verticalCenter; checked: pg.st.hasWifi && pg.st.wifiOn
                onToggled: (on) => { pg.st = Object.assign({}, pg.st, { wifiOn: on }); win.call("sb.net.set_wifi", [on], pg.load) } } }
    }
    SListIn { repeater: netRep }
    Repeater {
        id: netRep
        model: pg.st.hasWifi && pg.st.wifiOn ? pg.nets : []
        SRow {
            Layout.leftMargin: 24
            icon: modelData.signal > 66 ? "network-wireless-signal-excellent" : modelData.signal > 33 ? "network-wireless-signal-good" : "network-wireless-signal-weak"
            title: modelData.ssid
            subtitle: (modelData.inUse ? qsTr("연결됨") : modelData.known ? qsTr("저장됨") : "") + (modelData.secure ? (modelData.inUse || modelData.known ? " · " : "") + qsTr("보안") : (modelData.inUse || modelData.known ? " · " : "") + qsTr("개방형"))
            Row { spacing: 8
                SButton {
                    text: modelData.inUse ? qsTr("연결 끊기") : qsTr("연결"); kind: modelData.inUse ? "ghost" : "accent"
                    busy: pg.busySsid === modelData.ssid
                    onClicked: {
                        if (modelData.inUse) { var d = pg.st.devices.filter(function(x) { return x.type === "wifi" })[0]; win.call("sb.net.disconnect", [d ? d.dev : ""], pg.load) }
                        else if (modelData.secure && !modelData.known) { pg.target = modelData; pwField.text = ""; pwDlg.open() }
                        else pg.connect(modelData)
                    }
                }
                SButton { visible: modelData.known; text: qsTr("삭제"); onClicked: win.call("sb.net.forget", [modelData.ssid], function(r) { if (!r || r.ok !== true) win.toast(qsTr("연결을 삭제하지 못했습니다"), "g:cross"); pg.load() }) }
            }
        }
    }
    SListIn { repeater: ethRep }
    Repeater {
        id: ethRep
        model: pg.st.devices.filter(function(d) { return d.type === "ethernet" })
        SRow {
            // one key a card: the first stays "ethernet", network#ethernet-<dev> reaches the others
            key: index === 0 ? "ethernet" : "ethernet-" + modelData.dev; icon: "network-wired"; title: qsTr("이더넷 (") + modelData.dev + ")"
            subtitle: modelData.state.indexOf("connected") === 0 ? qsTr("연결됨 · ") + modelData.conn : modelData.state === "unavailable" ? qsTr("케이블이 연결되지 않음") : qsTr("연결 안 됨")
        }
    }
    SRow {
        key: "airplane"; icon: "g:airplane"; title: qsTr("비행기 모드"); subtitle: qsTr("Wi-Fi, Bluetooth 등 모든 무선 통신을 끕니다")
        SToggle { checked: !!pg.st.airplane
            onToggled: (on) => { pg.st = Object.assign({}, pg.st, { airplane: on }); win.call("sb.net.set_airplane", [on], function(r) { if (!r || !r.ok) win.toast(qsTr("비행기 모드를 바꾸지 못했습니다"), "g:cross"); pg.load() }) } }
    }
    SRow {
        key: "vpn"; icon: "network-vpn"; title: "VPN"
        subtitle: pg.st.vpns.length ? pg.st.vpns.map(function(v) { return v.name + (v.active ? qsTr(" (연결됨)") : "") }).join(", ") : qsTr("VPN 연결 추가, 연결 및 관리")
        chevron: true; onClicked: pg.navigate("netadv")
    }
    SHeader { text: qsTr("보안"); visible: pg.fw.installed }
    SRow {
        key: "firewall"; icon: "g:shield"; title: qsTr("방화벽")
        visible: pg.fw.installed
        subtitle: pg.fwBusy ? qsTr("바꾸는 중…")
                : pg.fw.other ? qsTr("다른 방화벽(") + pg.fw.other + qsTr(")을 쓰고 있어서 DelayOS 방화벽은 꺼져 있습니다")
                : pg.fw.bootOff ? qsTr("부팅 옵션(delay.firewall=off)으로 꺼져 있습니다")
                : fwToggle.on ? qsTr("밖에서 이 PC로 먼저 걸어오는 연결을 막습니다. 내가 시작한 연결과 집 안 네트워크의 게임, 스트리밍, 기기 연결은 그대로 됩니다.")
                              + (pg.fw.rules > 0 ? qsTr(" 직접 연 포트 규칙 ") + pg.fw.rules + qsTr("개.") : "")
                : qsTr("꺼져 있습니다. 이 PC의 열린 포트에 다른 기기가 접속할 수 있습니다. 공용 Wi-Fi에서는 켜 두세요.")
        SToggle {
            id: fwToggle
            enabled: !pg.fwBusy && pg.fw.other === "" && !pg.fw.bootOff
            checked: !!pg.fw.on
            onToggled: (on) => { if (on) pg.setFirewall(true); else { fwToggle.sync(); fwDlg.open() } }
        }
    }
    SHeader { text: qsTr("관련 설정") }
    SRow { key: "netprops"; icon: "g:web"; title: qsTr("네트워크 속성"); subtitle: qsTr("IP, DNS, 데이터 통신 연결, 프록시, 모바일 핫스팟"); chevron: true; onClicked: pg.navigate("netprops") }
    SRow { icon: "configure"; title: qsTr("고급 네트워크 설정"); subtitle: qsTr("VPN, IPv6, 회사 Wi-Fi(802.1X) 및 기타 옵션"); chevron: true; onClicked: pg.navigate("netadv") }

    SDialog {
        id: fwDlg
        parent: pg
        title: qsTr("방화벽을 끌까요?")
        text: qsTr("끄면 이 PC에서 열려 있는 모든 포트(원격 접속, 파일 공유 등)에 같은 네트워크의 다른 기기가 접속할 수 있습니다. 공용 Wi‑Fi에서는 끄지 마세요. 언제든 여기서 다시 켤 수 있습니다.")
        acceptText: qsTr("끄기")
        onAccepted: { fwDlg.close(); pg.setFirewall(false) }
    }
    SDialog {
        id: pwDlg
        parent: pg
        title: pg.target ? pg.target.ssid : ""
        text: qsTr("네트워크 보안 키를 입력하세요")
        acceptText: qsTr("연결")
        busy: pg.busySsid !== ""
        SField { id: pwField; search: false; password: true; placeholder: qsTr("암호"); Layout.fillWidth: true; implicitHeight: 34; onAccepted: pwDlg.accepted() }
        // (WPA keys are 8 characters or more, WEP keys 5 or 13: fewer than 5 cannot be right)
        onAccepted: { if (pwField.text.length >= 5 || pwField.text.length === 0) pg.connect(pg.target, pwField.text); else win.toast(qsTr("보안 키가 너무 짧습니다"), "g:cross") }
    }
}
