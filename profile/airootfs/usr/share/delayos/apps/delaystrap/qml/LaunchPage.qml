import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// 배포: what /usr/bin/delaystrap does around Sober (~/.config/delaystrap/launch.conf), resource controls,
// cleanup, NVIDIA options (only on NVIDIA), web links, logs.
Page {
    id: pg
    icon: "g:power"
    title: "배포"
    subtitle: "Roblox를 시작할 때 DelayStrap이 적용하는 옵션입니다."
    readonly property var o: app.st.opts || {}
    property var links: null
    property var hw: ({ nvidia: false, cpus: 1, memGB: 0 })
    property var disk: null
    function setOpt(k, v) { app.call("dsback.set_opt", [k, typeof v === "boolean" ? (v ? "1" : "0") : String(v)], function() { app.load() }) }
    function mb(n) { return n >= 1073741824 ? (n / 1073741824).toFixed(1) + " GB" : Math.round(n / 1048576) + " MB" }
    function loadDisk() { app.call("dsback.storage", [], function(r) { pg.disk = r }) }
    Component.onCompleted: {
        app.call("dsback.gpu", [], function(r) { if (r) pg.hw = r })
        app.call("dsback.handler_status", [], function(r) { pg.links = r })
        loadDisk()
    }

    SHeader { text: "일반" }
    SRow { icon: "g:monitor"; title: "수직 동기화"; subtitle: "끄면 프레임이 완성되는 즉시 화면에 나옵니다(지연 최소, 찢김이 보일 수 있음). VRR 모니터에서는 찢김 없이 동작합니다."
        SToggle { checked: pg.o.vsync === "1"; onToggled: function(on) { pg.setOpt("vsync", on) } } }
    SRow { icon: "g:monitor"; title: "전체 화면 모드 (gamescope)"; subtitle: "gamescope 안에서 즉시 플립으로 실행합니다"
        SToggle { checked: pg.o.gamescope === "1"; onToggled: function(on) { pg.setOpt("gamescope", on) } } }
    SRow { icon: "g:cross"; title: "다른 Roblox 닫기"; subtitle: "시작할 때 이미 실행 중인 Sober를 종료합니다(여러 개 동시 실행은 Roblox가 금지)"
        SToggle { checked: pg.o.kill === "1"; onToggled: function(on) { pg.setOpt("kill", on) } } }
    SRow { icon: "g:power"; title: "플레이 후 DelayStrap 닫기"; subtitle: "플레이를 누르면 이 창을 닫습니다. 게임 중에는 DelayStrap이 실행되지 않습니다(CPU 0%)."
        SToggle { checked: pg.o.close !== "0"; onToggled: function(on) { pg.setOpt("close", on) } } }

    SHeader { text: "리소스 제어" }
    SRow { icon: "g:gamepad"; title: "게이밍 모드"; subtitle: "Sober의 GameMode가 켜져 있으면 게임 동안 DelayOS 게이밍 모드(성능 전원, 게임 스케줄러, X3D V-Cache 코어 우선, 우선순위 상승)가 적용됩니다."
        SButton { text: "GameMode 설정"; onClicked: app.go("sober") } }
    SRow { icon: "g:hdd"; title: "CPU 코어 제한"; subtitle: "비우면 자동(GameMode가 X3D/P-코어를 고릅니다). 예: 0-7 (CPU " + pg.hw.cpus + "개)"
        SField { implicitWidth: 120; search: false; text: pg.o.cpus || ""; placeholder: "자동"; onAccepted: pg.setOpt("cpus", text.replace(/[^0-9,\-]/g, "")) } }
    SRow { icon: "g:hdd"; title: "메모리 제한"; subtitle: "Roblox가 쓸 수 있는 최대 메모리(GB). 비우면 제한 없음 (전체 " + pg.hw.memGB + " GB)"
        SField { implicitWidth: 120; search: false; text: pg.o.mem || ""; placeholder: "제한 없음"; onAccepted: pg.setOpt("mem", text.replace(/[^0-9]/g, "")) } }

    SHeader { visible: pg.hw.nvidia; text: "NVIDIA" }
    SRow { visible: pg.hw.nvidia; icon: "g:monitor"; title: "저지연 모드 (대기 프레임)"; subtitle: "드라이버가 미리 준비하는 프레임 수. 1 = 최저 지연(NVIDIA 제어판의 '저지연 모드: 켜기'에 해당)"
        SDropdown { model: ["1 (최저 지연)", "2", "3", "앱 설정"]; currentIndex: Math.max(0, ["1", "2", "3", "app"].indexOf(pg.o.nvframes || "1"))
                    onActivated: function(i) { pg.setOpt("nvframes", ["1", "2", "3", "app"][i]) } } }
    SRow { visible: pg.hw.nvidia; icon: "g:monitor"; title: "스레드 최적화"; subtitle: "OpenGL 렌더러에서만 효과가 있습니다"
        SDropdown { model: ["자동", "켬", "끔"]; currentIndex: Math.max(0, ["", "1", "0"].indexOf(pg.o.nvthreaded || ""))
                    onActivated: function(i) { pg.setOpt("nvthreaded", ["", "1", "0"][i]) } } }

    SHeader { text: "정리" }
    SRow { icon: "g:hdd"; title: "Sober 캐시"; subtitle: pg.disk ? pg.mb(pg.disk.cache) : "확인 중…"
        SButton { text: "정리"; onClicked: app.call("dsback.cleanup", ["cache", 0], function(r) { toast.show(pg.mb(r && r.removed || 0) + " 정리했습니다", "g:check"); pg.loadDisk() }) } }
    SRow { icon: "g:terminal"; title: "7일보다 오래된 로그"; subtitle: pg.disk ? "로그 전체 " + pg.mb(pg.disk.logs) : "확인 중…"
        SButton { text: "정리"; onClicked: app.call("dsback.cleanup", ["logs", 7], function(r) { toast.show(pg.mb(r && r.removed || 0) + " 정리했습니다", "g:check"); pg.loadDisk() }) } }

    SHeader { text: "웹사이트 연결" }
    SRow { icon: "g:web"; title: "roblox.com의 [플레이] 버튼"
        subtitle: pg.links === null ? "확인 중…" : pg.links.ours ? "DelayStrap으로 열립니다 (창 없이 바로 시작)" : "다른 앱이 열고 있습니다: " + Object.keys(pg.links.handlers).map(function(k) { return pg.links.handlers[k] || "없음" }).join(", ")
        SButton { visible: pg.links !== null && !pg.links.ours; kind: "accent"; text: "DelayStrap으로 열기"
            onClicked: app.call("dsback.set_handler", [], function(r) { app.call("dsback.handler_status", [], function(s) { pg.links = s }) }) } }

    SHeader { text: "문제 해결" }
    SRow { icon: "g:terminal"; title: "로그 열기"; subtitle: "~/.var/app/org.vinegarhq.Sober/data/sober/sober_logs"; chevron: true
        onClicked: app.call("dsback.logs_dir", [], function(p) { if (p) sys.openUrl("file://" + p) }) }
    SRow { icon: "g:monitor"; title: "Sober 자체 설정 창"; subtitle: "Sober에 들어 있는 설정 창을 엽니다"; chevron: true; enabled: !!app.st.installed
        onClicked: sys.detach(["flatpak", "run", "org.vinegarhq.Sober", "config"]) }
}
