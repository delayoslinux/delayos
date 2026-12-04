import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// 시스템 › 도구: service options, DNS server, package repair, app shortcuts (like CachyOS Hello's tweaks
// and apps tabs). State comes from one asynchronous call (sb.tools.status: no privileges needed, nothing
// runs on the GUI thread while the page opens); every change is `pkexec delay-sys-helper tools-... `
// (install / clean-cache), spawned so its output can be shown. One job at a time.
SPage {
    id: pg
    property var st: ({ ok: false, opts: {} })
    property var det: null           // sb.tools.details: orphans, bpftune in a repository (the slow part)
    property bool loading: true
    property var pending: ({})        // option id -> wanted state while its job runs
    property string job: ""           // running job: "opt-<id>", "dns", "rep-<id>"
    property string jobLine: ""
    property string outFor: ""        // repair whose output card is shown
    property string outTitle: ""
    property string outText: ""
    property int outCode: -1          // -1 running
    property var dlg: null            // repair the confirmation is about
    property var preview: null        // reinstall dry run (sb.tools.reinstall_preview)
    property var orphList: null       // orphans listed in the dialog

    readonly property var dnsIds: ["auto", "cloudflare", "google", "quad9", "adguard"]
    readonly property var dnsNames: [qsTr("자동 (DHCP)"), "Cloudflare (1.1.1.1)", "Google (8.8.8.8)", "Quad9 (9.9.9.9)", "AdGuard (94.140.14.14)"]
    readonly property var units: ({ oomd: "systemd-oomd", bpftune: "bpftune", bluetooth: "bluetooth", ananicy: "ananicy-cpp" })

    // two calls side by side: the switches get their state from the fast one (about 8 ms)
    function load() {
        win.call("sb.tools.status", [], function(r) { pg.loading = false; if (r && !r.error) pg.st = r })
        win.call("sb.tools.details", [], function(r) { if (r && !r.error) pg.det = r })
    }
    function refresh() { load() }

    function opt(id) {
        var o = (st.opts && st.opts[id]) || { installed: false, enabled: false, active: false, available: false }
        if (id === "bpftune" && !o.installed && det) o = Object.assign({}, o, { available: !!det.bpftuneAvailable })
        return o
    }
    function shown(id) { return pending[id] !== undefined ? pending[id] : id === "gaming" ? !!st.gaming : id === "steamauto" ? !!st.steamAuto : opt(id).enabled }
    function setPending(id, v) { var p = Object.assign({}, pending); if (v === undefined) delete p[id]; else p[id] = v; pending = p }
    function dnsIndex() { var i = dnsIds.indexOf(st.dns || "auto"); return i < 0 ? 0 : i }
    function spawn(id, argv) { job = id; jobLine = ""; sys.spawn("tools-" + id, argv) }
    function helper(args) { return ["pkexec", sys.helper()].concat(args) }

    function toggle(id, on) {
        if (job !== "") return
        setPending(id, on)
        if (id === "psd") {
            if (on && !opt("psd").installed) spawn("opt-psd-install", helper(["install", "profile-sync-daemon"]))
            else spawn("opt-psd", ["systemctl", "--user", on ? "enable" : "disable", "--now", "psd.service"])
        } else if (id === "gaming") spawn("opt-gaming", ["/usr/local/bin/delay-gamemode", on ? "on" : "off"])
        else if (id === "steamauto") spawn("opt-steamauto", ["/usr/bin/delay-steam-launch", on ? "on" : "off"])
        else spawn("opt-" + id, helper(["tools-service", units[id], on ? "on" : "off"]))
    }
    readonly property var schedIds: ["bore", "lavd", "bpfland"]
    readonly property var schedNames: [qsTr("BORE (기본, 권장)"), qsTr("scx_lavd (실험)"), qsTr("scx_bpfland (실험)")]
    function schedIndex() { var i = schedIds.indexOf(st.sched || "bore"); return i < 0 ? 0 : i }
    function setSched(i) { if (job !== "" || schedIds[i] === (st.sched || "bore")) return; spawn("sched", helper(["cpu-scheduler", schedIds[i]])) }
    function setMitig(on) { if (job !== "") return; spawn("mitig", helper(["mitigations", on ? "on" : "off"])) }
    function setDns(i) { if (job !== "" || dnsIds[i] === (st.dns || "auto")) return; spawn("dns", helper(["tools-dns", dnsIds[i]])) }
    property var _outBuf: null        // log text not yet shown (see onProcLine)
    function flushOut() { outFlush.stop(); if (_outBuf !== null) { outText = _outBuf; _outBuf = null } }
    Timer { id: outFlush; interval: 50; onTriggered: pg.flushOut() }
    function repair(r) {
        outFlush.stop(); _outBuf = null
        outFor = r.id; outTitle = r.title; outText = ""; outCode = -1
        spawn("rep-" + r.id, helper(r.id === "orphans" ? ["tools-orphans"].concat(orphList ? orphList.map(function(o) { return o.name }) : []) : r.cmd))
    }
    function ask(r) {
        if (job !== "") return
        dlg = r
        if (r.id === "reinstall") { preview = null; win.call("sb.tools.reinstall_preview", [], function(p) { if (p && !p.error) pg.preview = p }) }
        if (r.id === "orphans") { orphList = null; win.call("sb.tools.orphans", [], function(p) { if (p && !p.error) pg.orphList = p.orphans }) }
        dlgLoader.active = true; dlgLoader.item.open()
    }

    Connections {
        target: sys
        function onProcLine(id, l) {
            if (id.indexOf("tools-") !== 0) return
            pg.jobLine = l
            if (id.indexOf("tools-rep-") === 0) {
                // the text is built per line as before, but handed to the card at most every 50 ms: each
                // assignment laid the whole log (up to 20 000 characters) out again and restarted the scroll,
                // per line of pacman output
                var cur = pg._outBuf !== null ? pg._outBuf : pg.outText
                var t = cur + (cur ? "\n" : "") + l
                if (t.length > 20000) t = t.substr(t.length - 16000)
                pg._outBuf = t
                if (!outFlush.running) outFlush.start()
            }
        }
        function onProcDone(id, code) {
            if (id.indexOf("tools-") !== 0) return
            pg.flushOut()
            var j = pg.job; pg.job = ""
            var cancelled = code === 126 || code === 127            // pkexec: authentication cancelled
            if (j === "opt-psd-install" && code === 0) { pg.load(); pg.spawn("opt-psd", ["systemctl", "--user", "enable", "--now", "psd.service"]); return }
            if (j.indexOf("rep-") === 0) pg.outCode = code
            if (j.indexOf("opt-") === 0) {
                var oid = j.substr(4).replace("-install", "")
                if (oid === "steamauto" && pg.jobLine) win.toast(pg.jobLine, code === 0 ? "g:check" : "g:cross")
                else if (code !== 0 && !cancelled) win.toast(qsTr("설정을 바꾸지 못했습니다"), "g:cross")
                win.call("sb.tools.status", [], function(r) { if (r && !r.error) pg.st = r; pg.setPending(oid, undefined) })
                return
            }
            if (j === "sched" || j === "mitig") {
                if (code === 0) win.toast(j === "mitig" ? qsTr("PC를 다시 시작하면 적용됩니다") : qsTr("CPU 스케줄러를 바꿨습니다"), "g:check")
                else if (!cancelled) win.toast(qsTr("설정을 바꾸지 못했습니다"), "g:cross")
                win.call("sb.tools.status", [], function(r) { if (r && !r.error) pg.st = r; schedDrop.currentIndex = pg.schedIndex(); mtg.checked = Qt.binding(function() { return pg.st.mitigNext !== false }) })
                return
            }
            if (j === "dns") {
                if (code === 0) win.toast(qsTr("DNS 서버를 바꿨습니다"))
                else if (!cancelled) win.toast(qsTr("DNS 서버를 바꾸지 못했습니다"), "g:cross")
                win.call("sb.tools.status", [], function(r) { if (r && !r.error) pg.st = r; dnsDrop.sync() })
                return
            }
            if (cancelled) { pg.outFor = ""; pg.load(); return }
            win.toast(code === 0 ? qsTr("완료했습니다") : qsTr("작업을 완료하지 못했습니다"), code === 0 ? "g:check" : "g:cross")
            pg.load()
        }
    }

    // ---- options --------------------------------------------------------------
    SHeader { text: qsTr("시스템 옵션") }
    Repeater {
        model: [
            { id: "psd", icon: "g:web", title: qsTr("브라우저 프로필을 메모리에서 사용 (psd)"),
              sub: qsTr("브라우저 프로필과 캐시를 RAM에 두고 주기적으로 디스크에 저장합니다. 디스크 쓰기가 줄고 브라우저가 빨라집니다.") },
            { id: "oomd", icon: "g:shield", title: qsTr("메모리 부족 시 자동 정리 (systemd-oomd)"),
              sub: qsTr("메모리가 바닥나 PC가 멈추기 전에 가장 많이 쓰는 앱을 종료합니다. DelayOS 기본값: 켬") },
            { id: "bpftune", icon: "speedometer", title: qsTr("네트워크 자동 튜닝 (bpftune)"),
              sub: qsTr("연결 상태에 맞춰 TCP 버퍼와 혼잡 제어를 자동으로 조정합니다") },
            { id: "bluetooth", icon: "network-bluetooth", title: qsTr("Bluetooth 서비스"),
              sub: qsTr("Bluetooth 장치를 쓰지 않으면 꺼서 메모리를 아낄 수 있습니다. DelayOS 기본값: 켬") },
            { id: "ananicy", icon: "system-run", title: qsTr("프로세스 우선순위 자동 조정 (ananicy-cpp)"),
              sub: qsTr("게임과 앞에 있는 앱에 CPU와 디스크를 먼저 줍니다 (CachyOS 규칙). DelayOS 기본값: 켬") }
        ]
        SRow {
            readonly property var o: pg.opt(modelData.id)
            readonly property bool busyNow: pg.job.indexOf("opt-" + modelData.id) === 0
            key: "t-" + modelData.id; icon: modelData.icon; title: modelData.title
            subtitle: busyNow ? (pg.jobLine || qsTr("바꾸는 중…"))
                    : pg.loading ? modelData.sub
                    : modelData.id === "bpftune" && !o.installed && !pg.det ? qsTr("설치할 수 있는지 확인하는 중…")
                    : !o.installed && !o.available ? (modelData.id === "bpftune" ? qsTr("설정된 저장소에 없습니다 (CachyOS 저장소를 켜면 설치할 수 있습니다)") : qsTr("설치되어 있지 않습니다"))
                    : !o.installed ? modelData.sub + qsTr(" · 켜면 설치합니다")
                    : modelData.id === "bluetooth" && o.enabled && !o.active ? modelData.sub + qsTr(" · 지금은 어댑터가 없습니다")
                    : modelData.sub
            SToggle {
                id: tg
                enabled: !pg.loading && pg.job === "" && (o.installed || o.available)
                checked: pg.shown(modelData.id)
                // the switch sets `checked` itself: bind it again so it follows the real state afterwards
                onToggled: (on) => { pg.toggle(modelData.id, on); tg.checked = Qt.binding(function() { return pg.shown(modelData.id) }) }
            }
        }
    }
    SRow {
        key: "t-dns"; icon: "delayos-sym-globe"; title: qsTr("DNS 서버")
        subtitle: pg.job === "dns" ? (pg.jobLine || qsTr("바꾸는 중…")) : qsTr("모든 네트워크 연결에 쓸 DNS 서버. 자동은 공유기(DHCP)가 알려 주는 서버를 씁니다.")
        SDropdown {
            id: dnsDrop
            implicitWidth: 200
            enabled: !pg.loading && pg.job === ""
            model: pg.dnsNames
            currentIndex: pg.dnsIndex()
            onActivated: (i) => pg.setDns(i)
        }
    }

    // ---- repair ---------------------------------------------------------------
    SHeader { text: qsTr("문제 해결") }
    Repeater {
        model: [
            { id: "verify", icon: "system-search", title: qsTr("시스템 파일 검사"), cmd: ["tools-verify"], btn: qsTr("검사"), ask: "" },
            { id: "sysrepair", icon: "system-software-update", title: qsTr("손상된 시스템 파일 복구"), cmd: ["tools-repair"], btn: qsTr("복구"),
              ask: qsTr("검사에서 찾은 손상된 패키지를 다시 설치합니다. 먼저 내려받은 패키지 캐시에서 같은 버전을 찾고, 없으면 인터넷에서 내려받습니다. 앱, 설정, 개인 파일은 그대로 두고 /etc의 바꾼 설정은 지우지 않습니다. 시작 전 상태는 스냅샷으로 남습니다.") },
            { id: "unlock", icon: "object-unlocked", title: qsTr("패키지 데이터베이스 잠금 해제"), cmd: ["tools-unlock"], btn: qsTr("해제"),
              ask: qsTr("업데이트가 강제로 중단되어 남은 잠금 파일(/var/lib/pacman/db.lck)을 지웁니다. 패키지 관리자가 실행 중이면 지우지 않습니다.") },
            { id: "keyring", icon: "delayos-sym-key", title: qsTr("패키지 서명 키 다시 설정"), cmd: ["tools-keyring"], btn: qsTr("다시 설정"),
              ask: qsTr("pacman 키링을 새로 만들고 설치된 키링(Arch, DelayOS, CachyOS)의 키를 다시 넣은 뒤 최신 키링 패키지를 설치합니다. 실패하면 이전 키링으로 되돌립니다.") },
            { id: "mirrors", icon: "g:swap", title: qsTr("다운로드 미러 순위 다시 매기기"), cmd: ["tools-mirrors"], btn: qsTr("실행"),
              ask: qsTr("Arch 미러의 속도를 잰 뒤 빠른 미러마다 실제로 파일을 내려받아 확인하고, 오류(429 등)를 내거나 느린 미러는 빼고 빠른 순서로 미러 목록을 다시 씁니다. 이전 목록은 mirrorlist.delay-bak으로 남습니다.") },
            { id: "cache", icon: "drive-harddisk", title: qsTr("패키지 캐시 정리"), cmd: ["clean-cache"], btn: qsTr("정리"),
              ask: qsTr("설치된 패키지마다 최신 파일 하나만 남기고, 제거된 패키지의 파일은 모두 지웁니다.") },
            { id: "orphans", icon: "edit-delete", title: qsTr("필요 없는 패키지 제거"), cmd: ["tools-orphans"], btn: qsTr("제거"),
              ask: qsTr("다른 패키지를 위해 설치되었지만 이제 아무것도 쓰지 않는 패키지를 제거합니다.") },
            { id: "reinstall", icon: "view-refresh", title: qsTr("모든 패키지 다시 설치"), cmd: ["tools-reinstall"], btn: qsTr("다시 설치"),
              ask: qsTr("저장소에서 설치한 모든 패키지를 내려받아 다시 설치합니다(최신 업데이트 포함). 손상된 시스템 파일을 고칠 때만 쓰세요.") }
        ]
        SRow {
            id: rr
            readonly property bool running: pg.job === "rep-" + modelData.id
            key: "t-" + modelData.id; icon: modelData.icon; title: modelData.title
            subtitle: running ? (pg.jobLine || qsTr("실행하는 중…")) : pg.repSub(modelData.id)
            SButton {
                text: modelData.btn
                busy: rr.running; enabled: pg.job === "" && pg.repOk(modelData.id)
                onClicked: modelData.id === "verify" ? pg.repair(modelData) : pg.ask(modelData)
            }
        }
    }
    // live output of the running (or last) repair: one card under the section, built only when needed
    Loader {
        Layout.fillWidth: true
        active: pg.outFor !== ""
        visible: active
        sourceComponent: Rectangle {
            id: card
            implicitHeight: oc.implicitHeight + 28
            radius: Theme.rSm; color: Theme.card; border.width: 1; border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.035) : "#E9E9EC"
            // comes in with a short fade and rise; new lines scroll up smoothly
            // (set before its first frame; no motion: complete in the first frame)
            transform: Translate { id: cardRise }
            Component.onCompleted: if (Theme.motion > 0) { card.opacity = 0.4; cardRise.y = 8; cardIn.start() }
            ParallelAnimation {
                id: cardIn
                NumberAnimation { target: card; property: "opacity"; to: 1; duration: Theme.listMs; easing.type: Easing.OutCubic }
                NumberAnimation { target: cardRise; property: "y"; to: 0; duration: Theme.pageMs; easing.type: Easing.OutCubic }
            }
            ColumnLayout {
                id: oc
                x: 18; y: 14; width: parent.width - 32; spacing: 8
                RowLayout {
                    Layout.fillWidth: true; spacing: 8
                    Loader { active: pg.outCode < 0; visible: active; sourceComponent: SSpinner { size: 12 } }
                    SText { Layout.fillWidth: true; font.weight: Font.DemiBold; font.pixelSize: 12
                        color: pg.outCode > 0 ? Theme.dangerText : Theme.text1
                        text: pg.outTitle + " · " + (pg.outCode < 0 ? qsTr("실행 중") : pg.outCode === 0 ? qsTr("완료") : qsTr("실패 (종료 코드 ") + pg.outCode + ")") }
                    SButton { visible: pg.outCode >= 0; text: qsTr("닫기"); kind: "link"; onClicked: pg.outFor = "" }
                }
                Flickable {
                    id: of
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(ot.implicitHeight, 180)
                    contentHeight: ot.implicitHeight; clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    TextEdit {
                        id: ot
                        width: of.width
                        readOnly: true; selectByMouse: true; wrapMode: TextEdit.WrapAnywhere
                        font.family: "monospace"; font.pixelSize: 12; color: Theme.text2
                        selectionColor: Theme.accent; selectedTextColor: Theme.textOnAccentDark
                        text: pg.outText || "…"
                        onTextChanged: { scrollOut.to = Math.max(0, of.contentHeight - of.height); scrollOut.restart() }
                    }
                    NumberAnimation { id: scrollOut; target: of; property: "contentY"; duration: (Theme.ms ? Theme.ms(120) : 120); easing.type: Easing.OutCubic }
                }
            }
        }
    }

    function repOk(id) {
        if (loading || !st.ok) return false
        if (id === "unlock") return !!st.lock && !st.pacmanRunning
        if (id === "orphans") return !!det && det.orphans.length > 0
        if (id === "cache") return st.cacheBytes > 0
        if (id === "sysrepair") return !!st.sysfiles && (st.sysfiles.damaged > 0 || st.sysfiles.db > 0 || st.sysfiles.keyring !== "ok")
        return true
    }
    function repSub(id) {
        if (loading) return qsTr("확인하는 중…")
        switch (id) {
        case "verify": return !st.sysfiles || !st.sysfiles.checked ? qsTr("누락되었거나 바뀐 시스템 파일, 패키지 데이터베이스, 서명 키를 검사합니다. 설치된 패키지 ") + st.packages + qsTr("개 · 1~2분 걸리고 아무것도 바꾸지 않습니다")
                       : st.sysfiles.damaged === 0 && st.sysfiles.db === 0 && st.sysfiles.keyring === "ok" ? qsTr("마지막 검사: 이상 없음 (") + new Date(st.sysfiles.checked * 1000).toLocaleString(Qt.locale(), qsTr("M월 d일 HH:mm")) + ")"
                       : qsTr("마지막 검사: 손상된 패키지 ") + st.sysfiles.damaged + qsTr("개 (파일 ") + st.sysfiles.files + qsTr("개)") + (st.sysfiles.db ? qsTr(" · 데이터베이스 항목 ") + st.sysfiles.db + qsTr("개") : "") + (st.sysfiles.keyring !== "ok" ? qsTr(" · 서명 키") : "")
        case "sysrepair": return repOk("sysrepair") ? qsTr("검사에서 찾은 문제를 고칩니다. 캐시에서 먼저, 없으면 인터넷에서 받습니다. 앱과 설정은 그대로 둡니다") : qsTr("먼저 '시스템 파일 검사'를 실행하세요. 문제가 있을 때만 켜집니다")
        case "unlock": return !st.lock ? qsTr("잠금 파일 없음 · 정상") : st.pacmanRunning ? qsTr("패키지 관리자가 실행 중입니다. 끝날 때까지 기다리세요.") : qsTr("잠금 파일이 남아 있습니다. 업데이트나 설치가 '데이터베이스를 잠글 수 없음' 오류로 실패하면 해제하세요.")
        case "keyring": return qsTr("'서명이 올바르지 않음' 오류로 업데이트가 안 될 때 · 키링: ") + (st.keyrings || []).join(", ")
        case "mirrors": return qsTr("업데이트 내려받기가 느릴 때 · ") + (st.mirrorTool ? st.mirrorTool + qsTr(" 사용") : qsTr("rate-mirrors(약 6 MB)를 설치해서 사용"))
        case "cache": return qsTr("내려받은 패키지 파일 ") + st.cache + qsTr(" · 최신 파일 하나만 남깁니다")
        case "orphans": return !det ? qsTr("확인하는 중…") : det.orphans.length ? qsTr("아무것도 쓰지 않는 패키지 ") + det.orphans.length + qsTr("개") : qsTr("필요 없는 패키지가 없습니다")
        case "reinstall": return qsTr("시스템 파일이 손상되었을 때만 · 설치된 패키지 ") + st.packages + qsTr("개 · 시간이 오래 걸립니다")
        }
        return ""
    }

    // ---- apps -----------------------------------------------------------------
    SHeader { text: qsTr("앱") }
    SRow { visible: pg.st.store !== false; key: "t-store"; icon: "g:bag"; title: qsTr("딜레이스토어"); subtitle: qsTr("앱 찾기, 설치, 업데이트"); chevron: true; onClicked: sys.detach(["delay-store"]) }
    SRow { key: "t-update"; icon: "g:package"; title: qsTr("업데이트 및 드라이버"); subtitle: qsTr("시스템 업데이트, 커널, 그래픽 드라이버"); chevron: true; onClicked: pg.navigate("update") }
    SRow {
        visible: pg.st.gamingCli !== false
        key: "t-gaming"; icon: "g:gamepad"; title: qsTr("게임 모드")
        subtitle: pg.job === "opt-gaming" ? qsTr("바꾸는 중…") : qsTr("최고 성능 전원 모드, GPU·전력 설정, 효과와 백그라운드 작업 멈춤 (상단 바에서도 켤 수 있음)")
        SToggle {
            id: gtg
            enabled: !pg.loading && pg.job === ""
            checked: pg.shown("gaming")
            onToggled: (on) => { pg.toggle("gaming", on); gtg.checked = Qt.binding(function() { return pg.shown("gaming") }) }
        }
    }
    SRow {
        visible: pg.st.steamAutoCli === true
        key: "t-steamauto"; icon: "g:gamepad"; title: qsTr("Steam 게임 자동 최적화")
        // the tool's last line says what happened (applied to N games / Steam is running, applied later)
        subtitle: pg.job === "opt-steamauto" ? qsTr("바꾸는 중…")
                  : qsTr("시작 옵션이 빈 게임에 게임 모드·저지연 자동 적용 (Steam이 꺼져 있을 때)")
        SToggle {
            id: satg
            enabled: !pg.loading && pg.job === ""
            checked: pg.shown("steamauto")
            onToggled: (on) => { pg.toggle("steamauto", on); satg.checked = Qt.binding(function() { return pg.shown("steamauto") }) }
        }
    }

    // ---- advanced (round 17): opt-ins that were measured or are risky; the defaults stay -----------
    SHeader { text: qsTr("고급") }
    SRow {
        visible: pg.st.schedExt === true
        key: "t-sched"; icon: "speedometer"; title: qsTr("CPU 스케줄러 (실험)")
        subtitle: pg.job === "sched" ? (pg.jobLine || qsTr("바꾸는 중…"))
                  : qsTr("기본값은 커널의 BORE입니다. sched-ext 스케줄러는 일부 하드웨어에서 도움이 될 수 있지만 테스트에서는 더 나빴습니다.")
        SDropdown {
            id: schedDrop
            implicitWidth: 200
            enabled: !pg.loading && pg.job === ""
            model: pg.schedNames
            currentIndex: pg.schedIndex()
            onActivated: (i) => pg.setSched(i)
        }
    }
    SRow {
        visible: pg.st.mitigCan === true
        key: "t-mitig"; icon: "g:shield"; title: qsTr("CPU 보안 보호")
        subtitle: pg.job === "mitig" ? (pg.jobLine || qsTr("바꾸는 중…"))
                  : (pg.st.mitigNext !== false ? "" : qsTr("꺼짐 · ")) + qsTr("끄면 CPU 보안 보호가 꺼집니다. 더 빠르지만 덜 안전합니다. 공용 PC나 인터넷 뱅킹을 하는 PC에서는 권장하지 않습니다.")
                    + (pg.st.mitigRunning !== undefined && pg.st.mitigRunning !== (pg.st.mitigNext !== false) ? qsTr(" (다시 시작하면 적용)") : "")
        SToggle {
            id: mtg
            enabled: !pg.loading && pg.job === ""
            checked: pg.st.mitigNext !== false
            onToggled: (on) => pg.setMitig(on)
        }
    }

    // ---- confirmation (built at the first use, not when the page opens) ---------
    Loader { id: dlgLoader; active: false; visible: false; sourceComponent: dlgComp }
    Component {
        id: dlgComp
        SDialog {
            id: confirmDlg; parent: pg; cardWidth: 460
            title: pg.dlg ? pg.dlg.title + (pg.dlg.id === "reinstall" ? "?" : "") : ""
            text: pg.dlg ? pg.dlg.ask + (pg.dlg.id === "mirrors" && !pg.st.mirrorTool ? qsTr(" 먼저 rate-mirrors(약 6 MB)를 설치합니다.") : "") : ""
            acceptText: pg.dlg ? pg.dlg.btn : qsTr("확인")
            acceptKind: pg.dlg && pg.dlg.id === "reinstall" ? "danger" : "accent"
            busy: !!pg.dlg && ((pg.dlg.id === "orphans" && pg.orphList === null) || (pg.dlg.id === "reinstall" && pg.preview === null))
            // reinstall: strong warning + what a dry run says
            Rectangle {
                visible: !!pg.dlg && pg.dlg.id === "reinstall"
                Layout.fillWidth: true; implicitHeight: wc.implicitHeight + 20; radius: Theme.rSm
                color: Qt.rgba(0.77, 0.17, 0.11, Theme.dark ? 0.20 : 0.10)
                ColumnLayout { id: wc; x: 12; y: 10; width: parent.width - 24; spacing: 4
                    SText { text: qsTr("주의"); font.weight: Font.DemiBold; color: Theme.dangerText }
                    SText { Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 12
                        text: qsTr("· 끝날 때까지 PC를 끄거나 네트워크를 끊지 마세요. 중간에 끊기면 시스템이 시작되지 않을 수 있습니다.\n· 노트북은 전원을 연결하세요.\n· 시스템 스냅샷이 켜져 있으면 시작 전 상태가 자동으로 저장됩니다(복구 › 시스템 스냅샷).") }
                    SText { Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 12; role: "sub"
                        text: pg.preview === null ? qsTr("미리 확인하는 중…") : qsTr("다시 설치할 패키지 ") + pg.preview.count + qsTr("개 · 내려받을 크기 최대 ") + (pg.preview.size || qsTr("알 수 없음"))
                              + (pg.preview.foreign ? qsTr(" · 저장소에 없거나 버전이 다른 패키지 ") + pg.preview.foreign + qsTr("개는 그대로 둡니다(낮은 버전으로 바꾸지 않음)") : "") }
                }
            }
            // orphans: the list first
            SText {
                visible: !!pg.dlg && pg.dlg.id === "orphans"
                Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 12
                text: pg.orphList === null ? qsTr("목록을 읽는 중…") : pg.orphList.length === 0 ? qsTr("필요 없는 패키지가 없습니다.")
                      : pg.orphList.length + qsTr("개: ") + pg.orphList.slice(0, 40).map(function(o) { return o.name }).join(", ") + (pg.orphList.length > 40 ? qsTr(" 외 ") + (pg.orphList.length - 40) + qsTr("개") : "")
            }
            onAccepted: {
                if (busy) return
                confirmDlg.close()
                if (pg.dlg.id === "orphans" && (!pg.orphList || pg.orphList.length === 0)) return
                pg.repair(pg.dlg)
            }
        }
    }
}
