// 하는 일: 고급 네트워크 설정 페이지예요. VPN 가져오기·연결·이름 바꾸기·삭제, 연결별 IPv6 켜기/끄기,
//   회사 Wi-Fi(802.1X) 연결, 저장된 모든 연결 목록과 삭제를 해요. (12-10: KDE의 kcm_networkmanagement 창 대신)
// 부르는 곳: 네트워크 페이지와 네트워크 속성 페이지의 "고급 네트워크 설정" (registry.js의 netadv).
import QtQuick
import QtQuick.Layouts
import QtCore
import DelayUI
import DelaySys
import "../components"
import "../controls"

SPage {
    id: pg
    property var st: ({ vpns: [], ipv6: [], all: [], plugins: ["wireguard"], hasWifi: false })
    property string busy: ""          // uuid of the profile being changed ("8021x" for the Wi-Fi form, "import")
    property var target: null         // profile of the rename / delete dialog
    readonly property bool hasOvpn: st.plugins.indexOf("openvpn") >= 0

    function load() { win.call("sb.netadv.state", [], function(r) { if (r && !r.error) pg.st = r }) }
    function refresh() { load() }        // (SPage calls it when the page is built and shown)

    function typeLabel(t) {
        return ({ "802-11-wireless": "Wi-Fi", "802-3-ethernet": qsTr("이더넷"), "vpn": "VPN", "wireguard": "WireGuard",
                  "bridge": qsTr("브리지"), "bond": qsTr("본딩"), "vlan": "VLAN", "gsm": qsTr("모바일 데이터"),
                  "cdma": qsTr("모바일 데이터"), "bluetooth": "Bluetooth", "tun": qsTr("터널"), "wifi-p2p": "Wi-Fi Direct" })[t] || t
    }
    function kindLabel(k) { return ({ wireguard: "WireGuard", openvpn: "OpenVPN", vpnc: "Cisco VPN", openconnect: "OpenConnect" })[k] || k }
    // one answer for every action: toast, then the lists again
    function act(fn, args, uuid, okText, failText) {
        if (pg.busy !== "") return
        pg.busy = uuid
        win.call(fn, args, function(r) {
            pg.busy = ""
            if (r && !r.error && r.ok === true) { if (okText) win.toast(okText) }
            else win.toast(failText, "g:cross")
            pg.load()
        })
    }
    function importFile(path) {
        if (pg.busy !== "") return
        pg.busy = "import"
        win.call("sb.netadv.vpn_import", [path], function(r) {
            pg.busy = ""
            if (r && r.ok) win.toast(qsTr("VPN을 추가했습니다"))
            else if (r && r.msg === "type") win.toast(pg.hasOvpn ? qsTr(".conf(WireGuard) 또는 .ovpn(OpenVPN) 파일만 가져올 수 있습니다") : qsTr(".conf(WireGuard) 파일만 가져올 수 있습니다"), "g:cross")
            else if (r && r.msg === "plugin") win.toast(qsTr("OpenVPN 지원(networkmanager-openvpn)이 설치되어 있지 않습니다"), "g:cross")
            else win.toast(qsTr("VPN 파일을 가져오지 못했습니다"), "g:cross")
            pg.load()
        })
    }

    // ---- VPN
    SHeader { text: "VPN" }
    SRow {
        key: "na-vpnadd"; icon: "list-add"; title: qsTr("VPN 추가: 파일 가져오기")
        subtitle: pg.hasOvpn ? qsTr("WireGuard 설정 파일(.conf) 또는 OpenVPN 파일(.ovpn)") : qsTr("WireGuard 설정 파일(.conf)")
        SButton { text: qsTr("파일 찾아보기"); busy: pg.busy === "import"; onClicked: { picker.active = true; picker.item.open() } }
    }
    SListIn { repeater: vpnRep }
    Repeater {
        id: vpnRep
        model: pg.st.vpns
        SRow {
            required property var modelData
            icon: "network-vpn"; title: modelData.name
            subtitle: pg.kindLabel(modelData.kind) + (modelData.active ? qsTr(" · 연결됨") : "")
            Row { spacing: 8
                SButton { text: modelData.active ? qsTr("연결 끊기") : qsTr("연결"); kind: modelData.active ? "ghost" : "accent"
                    busy: pg.busy === modelData.uuid
                    onClicked: pg.act("sb.netadv.up", [modelData.uuid, !modelData.active], modelData.uuid,
                                      modelData.active ? qsTr("VPN 연결을 끊었습니다") : qsTr("%1에 연결했습니다").arg(modelData.name),
                                      modelData.active ? qsTr("연결을 끊지 못했습니다") : qsTr("VPN에 연결하지 못했습니다")) }
                SButton { text: qsTr("이름 바꾸기"); onClicked: { pg.target = modelData; nameField.text = modelData.name; renameDlg.open() } }
                SButton { text: qsTr("삭제"); onClicked: { pg.target = modelData; delDlg.open() } }
            }
        }
    }
    SRow { visible: pg.st.vpns.length === 0; icon: "network-vpn"; title: qsTr("VPN 연결이 없습니다"); subtitle: qsTr("VPN 제공자에게 받은 설정 파일을 가져오세요") }

    // ---- IPv6
    SHeader { text: "IPv6"; property string key: "na-ipv6"; function highlight() {} }
    SListIn { repeater: v6Rep }
    Repeater {
        id: v6Rep
        model: pg.st.ipv6
        SRow {
            required property var modelData
            icon: modelData.type === "802-11-wireless" ? "network-wireless" : "network-wired"
            title: modelData.name
            subtitle: qsTr("IPv6 사용 · %1 (%2)").arg(pg.typeLabel(modelData.type)).arg(modelData.dev)
            SToggle {
                id: v6t
                checked: !!modelData.on
                enabled: pg.busy === ""
                onToggled: (on) => {
                    pg.busy = modelData.uuid
                    win.call("sb.netadv.set_ipv6", [modelData.uuid, on], function(r) {
                        pg.busy = ""
                        if (!r || r.error || r.ok !== true) { v6t.sync(); win.toast(qsTr("IPv6 설정을 바꾸지 못했습니다"), "g:cross") }
                        pg.load()
                    })
                }
            }
        }
    }
    SRow { visible: pg.st.ipv6.length === 0; icon: "network-disconnect"; title: qsTr("사용 중인 연결이 없습니다") }

    // ---- 회사 Wi-Fi (802.1X)
    SHeader { text: qsTr("회사 또는 학교 Wi-Fi (802.1X)"); visible: pg.st.hasWifi }
    SRow {
        key: "na-8021x"; visible: pg.st.hasWifi; icon: "network-wireless"; title: qsTr("회사 Wi-Fi에 연결")
        subtitle: qsTr("WPA2/WPA3-Enterprise · PEAP 또는 TTLS, 사용자 이름과 암호")
        SButton { text: qsTr("설정"); kind: "accent"; busy: pg.busy === "8021x"
            onClicked: { ssidField.text = ""; idField.text = ""; entPw.text = ""; anonField.text = ""; eapDd.pick = 0; caDd.pick = 1; entDlg.open() } }
    }

    // ---- 모든 연결
    SHeader { text: qsTr("저장된 모든 연결"); property string key: "na-all"; function highlight() {} }
    SListIn { repeater: allRep }
    Repeater {
        id: allRep
        model: pg.st.all
        SRow {
            required property var modelData
            icon: modelData.type === "802-11-wireless" ? "network-wireless" : (modelData.type === "vpn" || modelData.type === "wireguard") ? "network-vpn" : "network-wired"
            title: modelData.name
            subtitle: pg.typeLabel(modelData.type) + (modelData.active ? qsTr(" · 연결됨") + (modelData.dev ? " (" + modelData.dev + ")" : "") : "")
            SButton { text: qsTr("삭제"); busy: pg.busy === modelData.uuid; onClicked: { pg.target = modelData; delDlg.open() } }
        }
    }

    SDialog {
        id: delDlg
        parent: pg
        title: qsTr("이 연결을 삭제할까요?")
        text: pg.target ? qsTr("'%1' 연결과 저장된 암호가 삭제됩니다. 다시 쓰려면 처음부터 다시 설정해야 합니다.").arg(pg.target.name) : ""
        acceptText: qsTr("삭제"); acceptKind: "danger"
        onAccepted: { delDlg.close(); if (pg.target) pg.act("sb.netadv.delete", [pg.target.uuid], pg.target.uuid, qsTr("연결을 삭제했습니다"), qsTr("연결을 삭제하지 못했습니다")) }
    }
    SDialog {
        id: renameDlg
        parent: pg
        title: qsTr("VPN 이름 바꾸기")
        acceptText: qsTr("바꾸기")
        SField { id: nameField; search: false; placeholder: qsTr("이름"); Layout.fillWidth: true; implicitHeight: 34; onAccepted: renameDlg.accepted() }
        onAccepted: {
            var n = nameField.text.trim()
            if (!n) { win.toast(qsTr("이름을 입력하세요"), "g:cross"); return }
            renameDlg.close()
            if (pg.target && n !== pg.target.name) pg.act("sb.netadv.rename", [pg.target.uuid, n], pg.target.uuid, "", qsTr("이름을 바꾸지 못했습니다"))
        }
    }
    SDialog {
        id: entDlg
        parent: pg
        cardWidth: 440
        title: qsTr("회사 Wi-Fi에 연결")
        text: qsTr("네트워크 관리자에게 받은 정보를 입력하세요")
        acceptText: qsTr("연결")
        busy: pg.busy === "8021x"
        SField { id: ssidField; search: false; placeholder: qsTr("네트워크 이름 (SSID)"); Layout.fillWidth: true; implicitHeight: 34 }
        RowLayout { Layout.fillWidth: true; spacing: 8
            SText { text: qsTr("인증 방법"); Layout.fillWidth: true }
            SDropdown { id: eapDd; property int pick: 0; readonly property var vals: ["peap", "ttls"]
                model: ["PEAP (MSCHAPv2)", "TTLS (MSCHAPv2)"]; currentIndex: pick; onActivated: (i) => pick = i } }
        SField { id: idField; search: false; placeholder: qsTr("사용자 이름 (ID)"); Layout.fillWidth: true; implicitHeight: 34 }
        SField { id: entPw; search: false; password: true; placeholder: qsTr("암호"); Layout.fillWidth: true; implicitHeight: 34; onAccepted: entDlg.accepted() }
        SField { id: anonField; search: false; placeholder: qsTr("익명 ID (선택)"); Layout.fillWidth: true; implicitHeight: 34 }
        RowLayout { Layout.fillWidth: true; spacing: 8
            SText { text: qsTr("CA 인증서"); Layout.fillWidth: true }
            SDropdown { id: caDd; property int pick: 1; readonly property var vals: ["none", "system"]
                model: [qsTr("확인 안 함"), qsTr("시스템 인증서 사용")]; currentIndex: pick; onActivated: (i) => pick = i } }
        onAccepted: {
            if (pg.busy !== "") return
            if (!ssidField.text.trim() || !idField.text.trim() || !entPw.text) { win.toast(qsTr("네트워크 이름, 사용자 이름, 암호를 입력하세요"), "g:cross"); return }
            pg.busy = "8021x"
            var ssid = ssidField.text.trim()
            win.call("sb.netadv.enterprise", [ssid, eapDd.vals[eapDd.pick], idField.text, entPw.text, anonField.text, caDd.vals[caDd.pick]], function(r) {
                pg.busy = ""
                if (r && r.ok) { entPw.text = ""; entDlg.close(); win.toast(qsTr("%1에 연결했습니다").arg(ssid)) }
                else if (r && r.msg === "format") win.toast(qsTr("입력한 값의 형식이 맞지 않습니다"), "g:cross")
                else win.toast(qsTr("연결하지 못했습니다. 사용자 이름, 암호, 인증 방법을 확인하세요"), "g:cross")
                pg.load()
            })
        }
    }
    // the portal file dialog is loaded at the first use, not with the page
    Loader {
        id: picker; active: false
        sourceComponent: Component {
            FileDialogShim {
                title: qsTr("VPN 설정 파일 선택")
                nameFilters: pg.hasOvpn ? [qsTr("VPN 설정 파일 (*.conf *.ovpn)")] : [qsTr("WireGuard 설정 파일 (*.conf)")]
                currentFolder: StandardPaths.writableLocation(StandardPaths.DownloadLocation)
                onPicked: (p) => pg.importFile(p)
            }
        }
    }
}
