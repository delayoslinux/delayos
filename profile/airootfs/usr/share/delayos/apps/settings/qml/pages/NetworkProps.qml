// 하는 일: 네트워크 속성 페이지예요. 지금 연결의 IP·DNS·데이터 통신 연결, 시스템 프록시, 모바일 핫스팟을 바꿔요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 file: "NetworkProps"를 보고 불러와요 (네트워크 페이지의 "속성").
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// 네트워크 및 인터넷 › 속성 (nmcli, kioslaverc). These were in KDE's network window; VPN, IPv6 and 802.1X stay there.
SPage {
    id: pg
    property var pr: ({ conn: null })
    property var px: ({ mode: "none", host: "", port: "", pac: "", noProxy: "" })
    property var hs: ({ hasWifi: false, on: false, ssid: "", dropsWifi: false })
    property bool read: false
    // the choice in the IP / DNS / proxy lists before it is saved (the fields show for "수동" / "직접 지정")
    property int ipPick: -1
    property int dnsPick: -1
    property string proxyPick: ""
    property bool busy: false
    readonly property bool manual: ipPick >= 0 ? ipPick === 1 : !!pr.manual
    readonly property bool dnsCustom: dnsPick >= 0 ? dnsPick === 1 : !!(pr.dns && pr.dns.length)
    readonly property string proxyMode: proxyPick !== "" ? proxyPick : px.mode
    readonly property var proxyModes: ["none", "manual", "pac"]

    function load() {
        win.call("sb.net.props", [], function(r) { if (r && !r.error) { pg.pr = r; pg.read = true; pg.ipPick = -1; pg.dnsPick = -1 } })
        win.call("sb.net.proxy", [], function(r) { if (r && !r.error) { pg.px = r; pg.proxyPick = "" } })
        win.call("sb.net.hotspot", [], function(r) { if (r && !r.error) { pg.hs = r; hsToggle.sync() } })
    }
    function refresh() { load() }
    // one answer for every save on this page: ok, a wrong format, or a refusal
    function done(r, okText) {
        pg.busy = false
        if (r && r.ok) win.toast(okText)
        else if (r && r.msg === "format") win.toast(qsTr("입력한 값의 형식이 맞지 않습니다"), "g:cross")
        else win.toast(qsTr("바꾸지 못했습니다"), "g:cross")
        pg.load()
    }
    function save(fn, args, okText) {
        if (busy) return
        busy = true
        win.call(fn, args, function(r) { pg.done(r, okText) })
    }

    SText {
        visible: pg.read && !pg.pr.conn
        text: qsTr("연결된 Wi-Fi나 이더넷이 없습니다. 연결하면 IP와 DNS를 바꿀 수 있습니다.")
        role: "sub"; wrapMode: Text.Wrap; Layout.fillWidth: true; Layout.bottomMargin: 8
    }

    // ---- IP and DNS of the connection in use
    SHeader { text: pg.pr.conn ? qsTr("IP 설정 · %1").arg(pg.pr.conn.name) : qsTr("IP 설정"); visible: !!pg.pr.conn }
    SRow {
        key: "np-ip"; visible: !!pg.pr.conn; icon: "network-wired"; title: qsTr("IP 할당")
        subtitle: pg.pr.ip ? qsTr("지금 IP %1").arg(pg.pr.ip + "/" + pg.pr.prefix) : ""
        SDropdown { id: ipDd; implicitWidth: 200; model: [qsTr("자동 (DHCP)"), qsTr("수동")]; currentIndex: pg.manual ? 1 : 0
            onActivated: (i) => { if (i === 0) { pg.ipPick = -1; if (pg.pr.manual) pg.save("sb.net.set_ipv4", [pg.pr.conn.uuid, false], qsTr("IP를 자동으로 받습니다")) } else pg.ipPick = 1 } }
    }
    SRow {
        visible: !!pg.pr.conn && pg.manual; Layout.leftMargin: 24; icon: "network-wired"; title: qsTr("IP 주소 / 접두사 길이")
        Row { spacing: 8
            SField { id: ipField; anchors.verticalCenter: parent.verticalCenter; width: 140; implicitHeight: 34; search: false; placeholder: "192.168.0.10"; text: pg.pr.ip || "" }
            SText { anchors.verticalCenter: parent.verticalCenter; text: "/" }
            SField { id: prefixField; anchors.verticalCenter: parent.verticalCenter; width: 52; implicitHeight: 34; search: false; placeholder: "24"; text: pg.pr.prefix ? String(pg.pr.prefix) : "24" }
        }
    }
    SRow {
        visible: !!pg.pr.conn && pg.manual; Layout.leftMargin: 24; icon: "network-wired"; title: qsTr("게이트웨이")
        Row { spacing: 8
            SField { id: gwField; anchors.verticalCenter: parent.verticalCenter; width: 140; implicitHeight: 34; search: false; placeholder: "192.168.0.1"; text: pg.pr.gateway || "" }
            SButton { anchors.verticalCenter: parent.verticalCenter; text: qsTr("저장"); kind: "accent"; busy: pg.busy
                onClicked: pg.save("sb.net.set_ipv4", [pg.pr.conn.uuid, true, ipField.text.trim(), prefixField.text.trim(), gwField.text.trim()], qsTr("IP 주소를 저장했습니다")) }
        }
    }
    SRow {
        key: "np-dns"; visible: !!pg.pr.conn; icon: "g:web"; title: qsTr("DNS 서버")
        subtitle: pg.dnsCustom ? "" : (pg.pr.dnsNow && pg.pr.dnsNow.length ? qsTr("네트워크에서 받음 · %1").arg(pg.pr.dnsNow.join(", ")) : qsTr("네트워크에서 받음"))
        SDropdown { implicitWidth: 200; model: [qsTr("자동"), qsTr("직접 지정")]; currentIndex: pg.dnsCustom ? 1 : 0
            onActivated: (i) => { if (i === 0) { pg.dnsPick = -1; if (pg.pr.dns.length) pg.save("sb.net.set_dns", [pg.pr.conn.uuid, []], qsTr("DNS 서버를 자동으로 받습니다")) } else pg.dnsPick = 1 } }
    }
    SRow {
        visible: !!pg.pr.conn && pg.dnsCustom; Layout.leftMargin: 24; icon: "g:web"; title: qsTr("DNS 주소")
        subtitle: qsTr("쉼표로 구분, 최대 3개")
        Row { spacing: 8
            SField { id: dnsField; anchors.verticalCenter: parent.verticalCenter; width: 220; implicitHeight: 34; search: false; placeholder: "1.1.1.1, 8.8.8.8"; text: (pg.pr.dns || []).join(", ") }
            SButton { anchors.verticalCenter: parent.verticalCenter; text: qsTr("저장"); kind: "accent"; busy: pg.busy
                onClicked: pg.save("sb.net.set_dns", [pg.pr.conn.uuid, dnsField.text], qsTr("DNS 서버를 저장했습니다")) }
        }
    }
    SRow {
        key: "np-metered"; visible: !!pg.pr.conn; icon: "g:swap"; title: qsTr("데이터 통신 연결")
        subtitle: qsTr("데이터 요금이 드는 연결에서 켜면 업데이트 같은 큰 다운로드를 미룹니다")
        SToggle { checked: !!pg.pr.metered
            onToggled: (on) => win.call("sb.net.set_metered", [pg.pr.conn.uuid, on], function(r) { if (!r || !r.ok) win.toast(qsTr("바꾸지 못했습니다"), "g:cross"); pg.load() }) }
    }

    // ---- 프록시 (KDE's system proxy: KDE apps, Chromium-based browsers, Firefox with "use system proxy")
    SHeader { text: qsTr("프록시") }
    SRow {
        key: "np-proxy"; icon: "g:web"; title: qsTr("프록시 서버")
        SDropdown { implicitWidth: 240; model: [qsTr("사용 안 함"), qsTr("직접 설정"), qsTr("자동 구성 스크립트 (PAC)")]
            currentIndex: Math.max(0, pg.proxyModes.indexOf(pg.proxyMode))
            onActivated: (i) => { if (i === 0) { pg.proxyPick = ""; if (pg.px.mode !== "none") pg.save("sb.net.set_proxy", ["none"], qsTr("프록시를 껐습니다")) } else pg.proxyPick = pg.proxyModes[i] } }
    }
    SRow {
        visible: pg.proxyMode === "manual"; Layout.leftMargin: 24; icon: "g:web"; title: qsTr("주소 / 포트")
        Row { spacing: 8
            SField { id: hostField; anchors.verticalCenter: parent.verticalCenter; width: 180; implicitHeight: 34; search: false; placeholder: "proxy.example.com"; text: pg.px.host || "" }
            SText { anchors.verticalCenter: parent.verticalCenter; text: ":" }
            SField { id: portField; anchors.verticalCenter: parent.verticalCenter; width: 70; implicitHeight: 34; search: false; placeholder: "8080"; text: pg.px.port || "" }
        }
    }
    SRow {
        visible: pg.proxyMode === "manual"; Layout.leftMargin: 24; icon: "g:web"; title: qsTr("프록시를 거치지 않을 주소")
        Row { spacing: 8
            SField { id: noProxyField; anchors.verticalCenter: parent.verticalCenter; width: 200; implicitHeight: 34; search: false; placeholder: "localhost, 127.0.0.1"; text: pg.px.noProxy || "" }
            SButton { anchors.verticalCenter: parent.verticalCenter; text: qsTr("저장"); kind: "accent"; busy: pg.busy
                onClicked: pg.save("sb.net.set_proxy", ["manual", hostField.text, portField.text, "", noProxyField.text], qsTr("프록시를 저장했습니다")) }
        }
    }
    SRow {
        visible: pg.proxyMode === "pac"; Layout.leftMargin: 24; icon: "g:web"; title: qsTr("스크립트 주소")
        Row { spacing: 8
            SField { id: pacField; anchors.verticalCenter: parent.verticalCenter; width: 260; implicitHeight: 34; search: false; placeholder: "http://example.com/proxy.pac"; text: pg.px.pac || "" }
            SButton { anchors.verticalCenter: parent.verticalCenter; text: qsTr("저장"); kind: "accent"; busy: pg.busy
                onClicked: pg.save("sb.net.set_proxy", ["pac", "", "", pacField.text], qsTr("프록시를 저장했습니다")) }
        }
    }

    // ---- 모바일 핫스팟
    SHeader { text: qsTr("모바일 핫스팟"); visible: pg.hs.hasWifi }
    SRow {
        key: "np-hotspot"; visible: pg.hs.hasWifi; icon: "network-wireless"; title: qsTr("모바일 핫스팟")
        subtitle: pg.hs.on ? qsTr("켜짐 · 네트워크 이름 %1").arg(pg.hs.ssid) : qsTr("이 PC의 인터넷 연결을 Wi-Fi로 다른 기기와 나눕니다")
        SToggle { id: hsToggle; checked: !!pg.hs.on; enabled: !pg.busy
            onToggled: (on) => { hsToggle.sync(); if (on) { ssidField.text = pg.hs.ssid; hsPw.text = ""; hsDlg.open() } else pg.save("sb.net.set_hotspot", [false], qsTr("핫스팟을 껐습니다")) } }
    }

    SHeader { text: qsTr("고급") }
    SRow { icon: "configure"; title: qsTr("고급 네트워크 설정"); subtitle: qsTr("VPN, IPv6, 회사 Wi-Fi(802.1X) 및 기타 옵션"); chevron: true; onClicked: sys.detach(["kcmshell6", "kcm_networkmanagement"]) }

    SDialog {
        id: hsDlg
        parent: pg
        title: qsTr("모바일 핫스팟 켜기")
        text: pg.hs.dropsWifi ? qsTr("Wi-Fi 카드가 하나라서 핫스팟이 켜져 있는 동안 지금의 Wi-Fi 연결은 끊깁니다. 이더넷으로 연결된 인터넷을 나눌 때 쓰세요.")
                              : qsTr("다른 기기에서 이 네트워크 이름을 찾아 암호로 연결합니다.")
        acceptText: qsTr("켜기")
        busy: pg.busy
        SField { id: ssidField; search: false; placeholder: qsTr("네트워크 이름"); Layout.fillWidth: true; implicitHeight: 34 }
        SField { id: hsPw; search: false; password: true; placeholder: qsTr("암호 (8자 이상)"); Layout.fillWidth: true; implicitHeight: 34; onAccepted: hsDlg.accepted() }
        onAccepted: {
            if (hsPw.text.length < 8) { win.toast(qsTr("암호는 8자 이상이어야 합니다"), "g:cross"); return }
            if (pg.busy) return
            pg.busy = true
            win.call("sb.net.set_hotspot", [true, ssidField.text, hsPw.text], function(r) {
                hsDlg.close(); hsPw.text = ""
                pg.done(r, qsTr("핫스팟을 켰습니다"))
            })
        }
    }
}
