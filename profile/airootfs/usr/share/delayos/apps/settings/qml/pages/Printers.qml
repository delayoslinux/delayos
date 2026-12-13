// 하는 일: 설정 › Bluetooth 및 장치 › 프린터 및 스캐너 페이지예요. 프린터 목록과 상태, 기본 프린터 정하기, 대기열 비우기,
// 테스트 페이지, 제거, 네트워크·USB 프린터 찾아 추가하기, 스캐너 목록을 맡아요. (12-10: KDE의 kcm_printer_manager 창 대신)
// 부르는 곳: Bluetooth 페이지의 "프린터 및 스캐너" (registry.js의 printers).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

SPage {
    id: pg
    property var st: ({ cups: true, printers: [], default: "", sane: false })
    property var found: []
    property bool searching: false
    property bool searched: false
    property string busy: ""            // "<action>:<printer or uri>" while a call runs
    property var scan: ({ sane: false, devices: [] })
    property var confirmP: null

    function load() {
        win.call("sb.printers.state", [], function(r) {
            if (!r || r.error) return
            pg.st = r
            if (r.sane) win.call("sb.printers.scanners", [], function(s) { if (s && !s.error) pg.scan = s })
        })
    }
    function refresh() { load() }
    function discover() {
        searching = true
        win.call("sb.printers.discover", [], function(r) {
            pg.searching = false; pg.searched = true
            pg.found = (r && !r.error && r.devices) ? r.devices : []
        })
    }
    // one action on a printer: busy mark, toast on the answer, reload
    function act(kind, fn, args, okText, failText) {
        busy = kind + ":" + args[0]
        win.call(fn, args, function(r) {
            pg.busy = ""
            if (r && !r.error && r.ok) { if (okText) win.toast(okText, "g:check") }
            else if (!(r && r.cancelled)) win.toast(failText, "g:cross")     // password prompt closed: nothing to say
            pg.load()
        })
    }
    function addDev(d) {
        busy = "add:" + d.uri
        win.call("sb.printers.add", [d.uri, d.name, d.id || ""], function(r) {
            pg.busy = ""
            if (r && !r.error && r.ok) {
                win.toast(qsTr("%1을(를) 추가했습니다").arg(d.name), "g:check")
                pg.found = pg.found.filter(function(x) { return x.uri !== d.uri })
            } else if (!(r && r.cancelled)) win.toast(r && r.noDriver && d.kind === "usb" ? qsTr("이 프린터에 맞는 드라이버를 찾지 못했습니다. 고급 프린터 설정에서 추가하세요.")
                                                                 : qsTr("프린터를 추가하지 못했습니다"), "g:cross")
            pg.load()
        })
    }
    function stateText(p) {
        var t = p.state === "printing" ? qsTr("인쇄 중") : p.state === "stopped" ? qsTr("일시 중지됨") : qsTr("준비됨")
        if (p.jobs > 0) t += " · " + qsTr("대기 중인 문서 %1개").arg(p.jobs)
        if (p.name === pg.st.default) t = qsTr("기본값") + " · " + t
        return t
    }
    component Line: RowLayout {
        property string k; property string v
        visible: v !== ""
        Layout.fillWidth: true; spacing: 12
        SText { text: k; role: "sub"; Layout.preferredWidth: 110 }
        SText { text: v; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    }

    SText {
        visible: !pg.st.cups; role: "sub"; Layout.fillWidth: true; wrapMode: Text.Wrap
        text: qsTr("인쇄 서비스(CUPS)가 설치되어 있지 않아 프린터를 쓸 수 없습니다.")
    }

    SRow {
        visible: pg.st.cups; key: "pr-add"; icon: "printer"
        title: qsTr("프린터 또는 스캐너 추가")
        subtitle: pg.searching ? qsTr("네트워크와 USB에서 프린터를 찾는 중…")
                : pg.searched && pg.found.length === 0 ? qsTr("새 프린터를 찾지 못했습니다. 프린터가 켜져 있고 같은 네트워크에 있는지 확인하세요.") : ""
        SButton { text: pg.searching ? qsTr("찾는 중…") : qsTr("장치 추가"); kind: "accent"; busy: pg.searching; onClicked: pg.discover() }
    }
    Repeater {
        id: foundRep
        model: pg.found
        SRow {
            required property var modelData
            icon: modelData.kind === "usb" ? "drive-removable-media-usb" : "network-wired"
            title: modelData.name
            subtitle: (modelData.kind === "usb" ? qsTr("USB") : qsTr("네트워크")) + (modelData.make && modelData.make !== modelData.name ? " · " + modelData.make : "")
                      + (modelData.driverless ? " · " + qsTr("드라이버 필요 없음") : "")
            SButton { text: qsTr("추가"); busy: pg.busy === "add:" + modelData.uri; enabled: pg.busy === "" || busy; onClicked: pg.addDev(modelData) }
        }
    }
    SListIn { repeater: foundRep }

    SHeader { visible: pg.st.cups; text: qsTr("프린터") }
    SText {
        visible: pg.st.cups && pg.st.printers.length === 0; role: "sub"; Layout.bottomMargin: 6
        text: qsTr("추가된 프린터가 없습니다. '장치 추가'를 눌러 프린터를 찾으세요.")
    }
    Repeater {
        id: prRep
        model: pg.st.printers
        SExpander {
            id: ex
            required property var modelData
            readonly property string n: modelData.name
            expanded: false
            icon: "printer"
            title: modelData.desc || modelData.name
            subtitle: pg.stateText(modelData)
            Flow {
                Layout.fillWidth: true; spacing: 8
                SButton {
                    visible: ex.n !== pg.st.default; text: qsTr("기본값으로 설정")
                    busy: pg.busy === "def:" + ex.n; enabled: pg.busy === "" || busy
                    onClicked: pg.act("def", "sb.printers.set_default", [ex.n], qsTr("%1을(를) 기본 프린터로 정했습니다").arg(ex.title), qsTr("기본 프린터를 바꾸지 못했습니다"))
                }
                SButton {
                    text: qsTr("테스트 페이지 인쇄")
                    busy: pg.busy === "test:" + ex.n; enabled: pg.busy === "" || busy
                    onClicked: pg.act("test", "sb.printers.test_page", [ex.n], qsTr("테스트 페이지를 보냈습니다"), qsTr("테스트 페이지를 보내지 못했습니다"))
                }
                SButton {
                    text: qsTr("인쇄 대기열 비우기"); enabled: ex.modelData.jobs > 0 && (pg.busy === "" || busy)
                    busy: pg.busy === "clear:" + ex.n
                    onClicked: pg.act("clear", "sb.printers.clear_queue", [ex.n], qsTr("인쇄 대기열을 비웠습니다"), qsTr("인쇄 대기열을 비우지 못했습니다"))
                }
                SButton {
                    text: qsTr("제거"); busy: pg.busy === "rm:" + ex.n; enabled: pg.busy === "" || busy
                    onClicked: { pg.confirmP = ex.modelData; confirm.open() }
                }
            }
            Line { k: qsTr("상태"); v: ex.modelData.state === "stopped" && ex.modelData.reason ? qsTr("일시 중지됨") + " · " + ex.modelData.reason : "" }
            Line { k: qsTr("이름"); v: ex.n }
            Line { k: qsTr("위치"); v: ex.modelData.location || "" }
            Line { k: qsTr("연결"); v: ex.modelData.uri || "" }
        }
    }
    SListIn { repeater: prRep }

    SHeader { visible: pg.scan.sane; text: qsTr("스캐너") }
    SText { visible: pg.scan.sane && pg.scan.devices.length === 0; role: "sub"; text: qsTr("연결된 스캐너가 없습니다.") }
    Repeater {
        model: pg.scan.sane ? pg.scan.devices : []
        SRow { required property var modelData; icon: "scanner"; title: modelData.name; subtitle: modelData.type }
    }

    SHeader { visible: pg.st.cups; text: qsTr("관련 설정") }
    SRow {
        visible: pg.st.cups; icon: "configure"; title: qsTr("고급 프린터 설정")
        subtitle: qsTr("드라이버를 직접 골라 프린터 추가")
        chevron: true; onClicked: sys.detach(["system-config-printer"])
    }

    SDialog {
        id: confirm; parent: pg
        title: pg.confirmP ? qsTr("%1 제거").arg(pg.confirmP.desc || pg.confirmP.name) : ""
        text: qsTr("이 프린터를 제거하면 대기 중인 문서도 같이 지워집니다.")
        acceptText: qsTr("제거"); acceptKind: "danger"
        onAccepted: {
            var p = pg.confirmP; confirm.close()
            pg.act("rm", "sb.printers.remove", [p.name], qsTr("프린터를 제거했습니다"), qsTr("프린터를 제거하지 못했습니다"))
        }
    }
}
