// 하는 일: 배포 페이지예요 — Roblox 를 켤 때 쓰는 옵션(수직 동기화, gamescope, CPU·메모리 제한), 정리, 문제 진단.
// 부르는 곳: main.qml 의 페이지 Loader(files.deploy). 옵션은 dsback.set_opt 가 launch.conf 에 저장해요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// 배포: what /usr/bin/delaystrap does around Sober (~/.config/delaystrap/launch.conf), resource controls,
// cleanup, NVIDIA options (only on NVIDIA), web links, logs.
Page {
    id: pg
    icon: "g:power"
    title: qsTr("배포")
    subtitle: qsTr("Roblox를 시작할 때 DelayStrap이 적용하는 옵션입니다.")
    readonly property var o: app.st.opts || {}
    property var links: null
    property var hw: ({ nvidia: false, cpus: 1, memGB: 0 })
    property bool fixing: false
    property var disk: null
    property var diag: null
    function setOpt(k, v) { app.call("dsback.set_opt", [k, typeof v === "boolean" ? (v ? "1" : "0") : String(v)], function() { app.load() }) }
    function mb(n) { return n >= 1073741824 ? (n / 1073741824).toFixed(1) + " GB" : Math.round(n / 1048576) + " MB" }
    function loadDisk() { app.call("dsback.storage", [], function(r) { pg.disk = r }) }
    // CPU / memory fields: saved when the field is left (Tab, a click elsewhere, another page), not only on
    // Enter; a typed value used to be lost without a word. Checked first: "0" GB and cores this PC does not
    // have were written as they were (Sober then did not start, or ran on no core at all).
    property bool hwKnown: false
    function cpusOk(v) {
        if (v === "") return true
        var parts = v.split(",")
        for (var i = 0; i < parts.length; i++) {
            var m = parts[i].match(/^(\d+)(?:-(\d+))?$/)
            if (!m) return false
            var a = parseInt(m[1]), b = m[2] !== undefined ? parseInt(m[2]) : a
            if (b < a || (pg.hwKnown && b >= pg.hw.cpus)) return false
        }
        return true
    }
    function memOk(v) { return v === "" || (/^\d+$/.test(v) && parseInt(v) >= 1 && (!pg.hwKnown || pg.hw.memGB <= 0 || parseInt(v) <= pg.hw.memGB)) }
    // msg "": the page is going away (another page picked); a wrong value is dropped without a toast, a right one
    // is saved through app (this page's own callbacks die with it)
    property var sent: ({})          // key -> value already handed to dsback (Enter, then leaving the field, then the page)
    onOChanged: sent = ({})          // the saved options came back: compare with them again
    function commit(field, key, ok, msg) {
        var v = field.text.replace(/\s+/g, "")
        if (v === (pg.o[key] || "") || v === sent[key]) return
        if (!ok(v)) {
            if (msg === "") return
            toast.show(msg, "g:cross")
            field.text = Qt.binding(function() { return pg.o[key] || "" })     // back to the saved value, following it again
            return
        }
        sent[key] = v
        if (msg === "") app.setOpt(key, v)
        else pg.setOpt(key, v)
    }
    // 주의(성능): 이걸 바꾸면 느려져요 — 세 가지를 뒤에서 동시에 물어봐요(xdg-mime 과 폴더 크기 재기는 오래 걸려서 화면을 기다리게 하면 안 돼요)
    Component.onCompleted: {
        app.call("dsback.gpu", [], function(r) { if (r) { pg.hw = r; pg.hwKnown = true } })
        app.call("dsback.handler_status", [], function(r) { pg.links = r })
        loadDisk()
    }

    SHeader { text: qsTr("일반") }
    SRow { icon: "g:monitor"; title: qsTr("수직 동기화"); subtitle: qsTr("끄면 프레임이 완성되는 즉시 화면에 나옵니다(지연 최소, 찢김이 보일 수 있음). VRR 모니터에서는 찢김 없이 동작합니다.")
        SToggle { checked: pg.o.vsync === "1"; onToggled: function(on) { pg.setOpt("vsync", on) } } }
    SRow { icon: "g:monitor"; title: qsTr("전체 화면 모드 (gamescope)"); subtitle: qsTr("gamescope 안에서 즉시 플립으로 실행합니다")
        SToggle { checked: pg.o.gamescope === "1"; onToggled: function(on) { pg.setOpt("gamescope", on) } } }
    SRow { icon: "g:cross"; title: qsTr("다른 Roblox 닫기"); subtitle: qsTr("시작할 때 이미 실행 중인 Sober를 종료합니다(여러 개 동시 실행은 Roblox가 금지)")
        SToggle { checked: pg.o.kill === "1"; onToggled: function(on) { pg.setOpt("kill", on) } } }
    SRow { icon: "g:power"; title: qsTr("플레이 후 DelayStrap 닫기"); subtitle: qsTr("플레이를 누르면 이 창을 닫습니다. 게임 중에는 DelayStrap이 실행되지 않습니다(CPU 0%).")
        SToggle { checked: pg.o.close !== "0"; onToggled: function(on) { pg.setOpt("close", on) } } }

    SHeader { text: qsTr("리소스 제어") }
    SRow { icon: "g:gamepad"; title: qsTr("게임 모드"); subtitle: qsTr("Sober의 GameMode가 켜져 있으면 게임 동안 DelayOS 게임 모드(성능 전원, 게임 스케줄러, X3D V-Cache 코어 우선, 우선순위 상승)가 적용됩니다.")
        SButton { text: qsTr("GameMode 설정"); onClicked: app.go("sober") } }
    SRow { icon: "g:hdd"; title: qsTr("CPU 코어 제한"); subtitle: qsTr("비우면 자동(GameMode가 X3D/P-코어를 고릅니다). 예: 0-7 (CPU ") + pg.hw.cpus + qsTr("개)")
        SField { id: cpusField; implicitWidth: 120; search: false; text: pg.o.cpus || ""; placeholder: qsTr("자동")
                 onEditingFinished: pg.commit(cpusField, "cpus", pg.cpusOk, pg.hwKnown ? qsTr("CPU 번호는 0부터 ") + (pg.hw.cpus - 1) + qsTr("까지 입력하세요 (예: 0-") + (pg.hw.cpus - 1) + qsTr(" 또는 0,2,4)") : qsTr("CPU 번호를 0-7 또는 0,2,4처럼 입력하세요"))
                 // 페이지가 닫힐 때도 한 번 더 저장해요(칸에 적어 놓고 바로 다른 페이지를 누른 경우)
                 Component.onDestruction: pg.commit(cpusField, "cpus", pg.cpusOk, "") } }
    SRow { icon: "g:hdd"; title: qsTr("메모리 제한"); subtitle: qsTr("Roblox가 쓸 수 있는 최대 메모리(GB). 비우면 제한 없음 (전체 ") + pg.hw.memGB + " GB)"
        SField { id: memField; implicitWidth: 120; search: false; text: pg.o.mem || ""; placeholder: qsTr("제한 없음")
                 onEditingFinished: pg.commit(memField, "mem", pg.memOk, pg.hwKnown && pg.hw.memGB > 0 ? qsTr("메모리 제한은 1부터 ") + pg.hw.memGB + qsTr("까지의 GB 수로 입력하세요") : qsTr("메모리 제한은 1 이상의 GB 수로 입력하세요"))
                 Component.onDestruction: pg.commit(memField, "mem", pg.memOk, "") } }

    SHeader { visible: pg.hw.nvidia; text: "NVIDIA" }
    SRow { visible: pg.hw.nvidia; icon: "g:monitor"; title: qsTr("저지연 모드 (대기 프레임)"); subtitle: qsTr("드라이버가 미리 준비하는 프레임 수. 1 = 최저 지연(NVIDIA 제어판의 '저지연 모드: 켜기'에 해당)")
        SDropdown { model: [qsTr("1 (최저 지연)"), "2", "3", qsTr("앱 설정")]; currentIndex: Math.max(0, ["1", "2", "3", "app"].indexOf(pg.o.nvframes || "1"))
                    onActivated: function(i) { pg.setOpt("nvframes", ["1", "2", "3", "app"][i]) } } }
    SRow { visible: pg.hw.nvidia; icon: "g:monitor"; title: qsTr("스레드 최적화"); subtitle: qsTr("OpenGL 렌더러에서만 효과가 있습니다")
        SDropdown { model: [qsTr("자동"), qsTr("켬"), qsTr("끔")]; currentIndex: Math.max(0, ["", "1", "0"].indexOf(pg.o.nvthreaded || ""))
                    onActivated: function(i) { pg.setOpt("nvthreaded", ["", "1", "0"][i]) } } }

    SHeader { text: qsTr("정리") }
    SRow { icon: "g:hdd"; title: qsTr("Sober 캐시"); subtitle: pg.disk ? pg.mb(pg.disk.cache) : qsTr("확인 중…")
        SButton { text: qsTr("정리"); onClicked: app.call("dsback.cleanup", ["cache", 0], function(r) { toast.show(pg.mb(r && r.removed || 0) + qsTr(" 정리했습니다"), "g:check"); pg.loadDisk() }) } }
    SRow { icon: "g:terminal"; title: qsTr("7일보다 오래된 로그"); subtitle: pg.disk ? qsTr("로그 전체 ") + pg.mb(pg.disk.logs) : qsTr("확인 중…")
        SButton { text: qsTr("정리"); onClicked: app.call("dsback.cleanup", ["logs", 7], function(r) { toast.show(pg.mb(r && r.removed || 0) + qsTr(" 정리했습니다"), "g:check"); pg.loadDisk() }) } }

    SHeader { text: qsTr("웹사이트 연결") }
    SRow { icon: "g:web"; title: qsTr("roblox.com의 [플레이] 버튼")
        subtitle: pg.links === null ? qsTr("확인 중…") : pg.links.ours ? qsTr("DelayStrap으로 열립니다 (창 없이 바로 시작)") : qsTr("다른 앱이 열고 있습니다: ") + Object.keys(pg.links.handlers).map(function(k) { return pg.links.handlers[k] || qsTr("없음") }).join(", ")
        SButton { visible: pg.links !== null && !pg.links.ours; kind: "accent"; text: qsTr("DelayStrap으로 열기")
            onClicked: app.call("dsback.set_handler", [], function(r) { app.call("dsback.handler_status", [], function(s) { pg.links = s }) }) } }

    SHeader { text: qsTr("문제 해결") }
    SRow { icon: "g:check"; title: qsTr("문제 진단"); subtitle: pg.diag === null ? qsTr("그래픽 오류·Cloudflare 차단·연결 문제를 확인합니다") : (pg.diag.length === 0 ? qsTr("확인 중…") : "")
        SButton { text: qsTr("진단"); onClicked: { pg.diag = []; app.call("dsback.health", [], function(r) { pg.diag = Array.isArray(r) ? r : [] }) } } }
    Repeater { model: pg.diag || []
        delegate: SRow { icon: modelData.level === "ok" ? "g:check" : "g:cross"; title: modelData.text.split(". ")[0]; subtitle: modelData.text.split(". ").slice(1).join(". ") + (modelData.fix === "dns" ? qsTr("  해결: 네트워크 설정에서 DNS를 1.1.1.1 / 1.0.0.1 로 바꾸세요") : "")
            SButton { visible: modelData.fix === "nvidia"; kind: "accent"; text: qsTr("확장 설치"); busy: pg.fixing   // 12-10: one flatpak install at a time
                onClicked: { if (pg.fixing) return; pg.fixing = true; toast.show(qsTr("설치 중… 몇 분 걸릴 수 있습니다"), "g:check"); app.call("dsback.fix_nvidia", [], function(r) { pg.fixing = false; toast.show(r && r.ok ? qsTr("설치했습니다. 다시 실행해 보세요") : qsTr("실패: ") + (r && r.error || ""), r && r.ok ? "g:check" : "g:cross") }) } } } }
    SRow { icon: "g:terminal"; title: qsTr("로그 열기"); subtitle: "~/.var/app/org.vinegarhq.Sober/data/sober/sober_logs"; chevron: true
        onClicked: app.call("dsback.logs_dir", [], function(p) { if (p) sys.openUrl("file://" + p) }) }
    SRow { icon: "g:monitor"; title: qsTr("Sober 자체 설정 창"); subtitle: qsTr("Sober에 들어 있는 설정 창을 엽니다"); chevron: true; enabled: !!app.st.installed
        onClicked: sys.detach(["flatpak", "run", "org.vinegarhq.Sober", "config"]) }
}
