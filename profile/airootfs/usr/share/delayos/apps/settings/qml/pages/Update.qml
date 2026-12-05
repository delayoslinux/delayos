import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// 업데이트 및 드라이버: pacman -Syu + flatpak update with progress; GPU/Wi-Fi driver detection (lspci).
SPage {
    id: pg
    property var upd: null
    property bool checking: false
    property string phase: ""        // "", "pacman", "flatpak"
    property real progress: 0
    property string line: ""
    property var drv: []
    property bool drvLoading: true
    property string drvJob: ""
    property string drvLine: ""
    property var autoSt: ({ on: true, text: "" })       // automatic updates (sb.system.autoupdate)
    property bool autoBusy: false
    property bool autoWant: true
    function loadAuto() { win.call("sb.system.autoupdate", [], function(r) { if (r && r.on !== undefined) pg.autoSt = r }) }
    function setAuto(on) {
        if (autoBusy) return
        autoBusy = true; autoWant = on
        sys.spawn("upd-auto", ["pkexec", sys.helper(), "autoupdate", on ? "on" : "off"])
    }

    property string lastCheck: ""       // time of the last check that got an answer (the page showed "now" at every redraw, also before any check and after a failed one)
    // when the last check got an answer (ms): showing the page again within 2 minutes does not check again (each check
    // is checkupdates + flatpak remote-ls over the network; going to another page and back ran both every time)
    property real checkedAt: 0
    function stamp() { var d = new Date(); return qsTr("%1월 %2일 ").arg(d.getMonth() + 1).arg(d.getDate()) + ("0" + d.getHours()).slice(-2) + ":" + ("0" + d.getMinutes()).slice(-2) }
    function check() {
        checking = true
        win.call("pkgs.check_updates", [], function(r) {
            pg.checking = false
            if (r && r.error) { win.toast(qsTr("업데이트를 확인하지 못했습니다. 인터넷 연결을 확인하세요"), "g:cross"); return }
            if (r) {
                pg.upd = r
                pg.lastCheck = pg.stamp()
                pg.checkedAt = Date.now()
                sys.kwrite("delayosrc", "Updates", "LastResult", r.count ? qsTr("업데이트 %1개 사용 가능").arg(r.count) : qsTr("최신 상태 · ") + pg.stamp())
            }
        })
    }
    function loadDrivers() { drvLoading = true; win.call("drivers.detect", [], function(r) { pg.drvLoading = false; if (Array.isArray(r)) pg.drv = r }) }
    function updateAll() {
        progress = 0; line = qsTr("업데이트를 준비하는 중…")
        if (upd && upd.pacman.length) { phase = "pacman"; sys.spawn("upd-pacman", ["pkexec", sys.helper(), "upgrade"]) }
        else startFlatpak()
    }
    function startFlatpak() {
        if (upd && upd.flatpak.length) { phase = "flatpak"; sys.spawn("upd-flatpak", ["flatpak", "update", "-y", "--noninteractive"]) }
        else finish(0)
    }
    function finish(code) {
        phase = ""
        if (code === 0) { win.toast(qsTr("업데이트를 설치했습니다")); sys.kwrite("delayosrc", "Updates", "LastResult", qsTr("최신 상태 · ") + stamp()); check() }
        else if (code !== 126 && code !== 127) win.toast(qsTr("업데이트를 완료하지 못했습니다"), "g:cross")      // 126/127: the password prompt was cancelled
    }
    // (not while updates are being installed: the page shows their progress)
    function refresh() { if (phase === "" && !checking && Date.now() - checkedAt > 120000) check(); if (drvJob === "") loadDrivers(); loadAuto() }

    Connections {
        target: sys
        function onProcLine(id, l) {
            if (id === "upd-pacman") {
                pg.line = l
                var m = l.match(/^\(\s*(\d+)\/(\d+)\)\s+(upgrading|installing|checking|loading|reinstalling)/)
                if (m) pg.progress = 0.45 + 0.5 * (+m[1] / +m[2]) * (m[3] === "upgrading" || m[3] === "installing" || m[3] === "reinstalling" ? 1 : 0.2)
                else if (l.indexOf("downloading") >= 0) pg.progress = Math.min(0.45, pg.progress + 0.01)
                else if (l.indexOf(":: Retrieving") === 0) pg.progress = 0.05
            } else if (id === "upd-flatpak") {
                pg.line = l
                var f = l.match(/(\d+)\/(\d+)/)
                if (f) pg.progress = (+f[1] - 1) / +f[2]
            } else if (id === "drv") pg.drvLine = l
        }
        function onProcDone(id, code) {
            if (id === "upd-pacman") { if (code === 0) pg.startFlatpak(); else pg.finish(code) }
            else if (id === "upd-flatpak") pg.finish(code)
            else if (id === "upd-auto") {
                pg.autoBusy = false
                if (code !== 0) autoToggle.sync()
                if (code === 0) win.toast(pg.autoWant ? qsTr("자동 업데이트를 켰습니다") : qsTr("자동 업데이트를 껐습니다"))
                else if (code !== 126 && code !== 127) win.toast(qsTr("자동 업데이트 설정을 바꾸지 못했습니다"), "g:cross")      // 126/127: the password prompt was cancelled
                pg.loadAuto()
            }
            else if (id === "drv") { pg.drvJob = ""; pg.loadDrivers(); win.toast(code === 0 ? qsTr("드라이버를 설치했습니다. 다시 시작하면 적용됩니다.") : qsTr("드라이버를 설치하지 못했습니다"), code === 0 ? "g:check" : "g:cross") }
        }
    }

    // ---- status card --------------------------------------------------------
    Rectangle {
        property string key: "check"          // search: "업데이트 확인"
        Layout.fillWidth: true
        Layout.preferredHeight: col.implicitHeight + 36
        radius: Theme.rSm; color: Theme.card; border.width: 1; border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.035) : "#E9E9EC"
        ColumnLayout {
            id: col
            x: 18; y: 18; width: parent.width - 36
            spacing: 10
            RowLayout {
                spacing: 16
                Rectangle { width: 48; height: 48; radius: 24; color: Theme.dark ? Qt.tint(Theme.card, Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.14)) : Qt.tint("#FFFFFF", Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.10))
                    Image { anchors.centerIn: parent; width: 26; height: 26; sourceSize: Qt.size(52, 52); source: win.navIcon("update") } }
                ColumnLayout { id: updInfo; spacing: 2; Layout.fillWidth: true; transform: Translate { id: updShift }
                    // checking -> result -> installing: the card's text fades up in place
                    SSwapIn { target: updInfo; shift: updShift; value: updTitle.text }
                    SText {
                        id: updTitle
                        font.pixelSize: 17; font.weight: Font.DemiBold
                        text: pg.phase !== "" ? (pg.phase === "pacman" ? qsTr("시스템 업데이트 설치 중") : qsTr("앱 업데이트 설치 중"))
                            : pg.checking ? qsTr("업데이트 확인 중…")
                            : !pg.upd ? qsTr("업데이트 확인")
                            : pg.upd.count ? qsTr("업데이트 %1개를 사용할 수 있습니다").arg(pg.upd.count) : qsTr("최신 상태입니다")
                    }
                    SText {
                        role: "sub"; font.pixelSize: 12; Layout.fillWidth: true
                        text: pg.phase !== "" ? pg.line
                            : pg.upd && pg.upd.count ? qsTr("시스템 ") + pg.upd.pacman.length + qsTr("개 · 앱 ") + pg.upd.flatpak.length + qsTr("개") + (pg.upd.kernel ? qsTr(" · 설치 후 다시 시작해야 합니다") : "")
                            : pg.lastCheck !== "" ? qsTr("마지막 확인: ") + pg.lastCheck : pg.checking ? qsTr("확인하는 중…") : qsTr("아직 확인하지 않았습니다")
                    }
                }
                SButton {
                    visible: pg.phase === ""
                    implicitHeight: 32
                    text: pg.upd && pg.upd.count ? qsTr("모두 설치") : qsTr("업데이트 확인")
                    kind: pg.upd && pg.upd.count ? "accent" : "ghost"
                    busy: pg.checking
                    onClicked: pg.upd && pg.upd.count ? pg.updateAll() : pg.check()
                }
            }
            SProgress { visible: pg.phase !== ""; Layout.fillWidth: true; value: pg.progress; indeterminate: pg.progress <= 0 }
        }
    }
    SExpander {
        visible: !!pg.upd && pg.upd.count > 0
        Layout.topMargin: 4
        icon: "view-list-details"; title: qsTr("업데이트 목록"); subtitle: qsTr("자세한 버전 정보")
        expanded: false
        Repeater {
            model: pg.upd ? pg.upd.pacman.concat(pg.upd.flatpak) : []
            RowLayout {
                Layout.fillWidth: true; Layout.leftMargin: 48
                SText { text: modelData.name; Layout.fillWidth: true; font.pixelSize: 12 }
                SText { text: (modelData.from ? modelData.from + " → " : "") + (modelData.to || ""); role: "sub"; font.pixelSize: 12 }
            }
        }
    }
    SRow {
        key: "autoupdate"; icon: "g:autoupdate"; title: qsTr("자동 업데이트")
        subtitle: pg.autoBusy ? qsTr("바꾸는 중…")
            : autoToggle.on ? (pg.autoSt.text !== "" ? pg.autoSt.text : qsTr("커널과 시스템, 앱을 하루에 한 번 알아서 업데이트합니다. 게임 중, 배터리 사용 중, 데이터 요금제 연결에서는 기다리고, 설치 전에 스냅샷을 만듭니다."))
            : qsTr("꺼져 있습니다. 보안 업데이트와 새 커널을 직접 설치해야 합니다.")
        SToggle {
            id: autoToggle
            enabled: !pg.autoBusy
            checked: !!pg.autoSt.on
            onToggled: (on) => pg.setAuto(on)
        }
    }
    SRow { icon: "g:bag"; title: qsTr("딜레이스토어"); subtitle: qsTr("앱 업데이트 및 새 앱"); chevron: true; onClicked: sys.detach(["delay-store", "--installed"]) }

    // ---- drivers ------------------------------------------------------------
    RowLayout {
        Layout.fillWidth: true; Layout.topMargin: 28; Layout.bottomMargin: 8
        SText { role: "header"; text: qsTr("드라이버"); Layout.fillWidth: true; property string key: "drivers"; function highlight() {} }
        SButton { text: qsTr("드라이버 앱 열기"); kind: "link"; onClicked: sys.detach(["delay-drivers"]) }
    }
    SSpinner { visible: pg.drvLoading; size: 22; Layout.alignment: Qt.AlignHCenter }
    SListIn { repeater: drvRep }
    Repeater {
        id: drvRep
        model: pg.drv
        SRow {
            icon: modelData.icon
            title: modelData.kind + " · " + modelData.name
            subtitle: pg.drvJob === modelData.slot ? pg.drvLine : (qsTr("사용 중: ") + modelData.driver + qsTr("  ·  권장: ") + modelData.recommended)
            Row { spacing: 8
                SText { visible: modelData.ok; text: qsTr("최신"); color: Theme.success; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter }
                SButton {
                    visible: !modelData.ok
                    text: qsTr("설치"); kind: "accent"; busy: pg.drvJob === modelData.slot; enabled: pg.drvJob === ""
                    onClicked: { pg.drvJob = modelData.slot; pg.drvLine = qsTr("설치를 준비하는 중…")
                        sys.spawn("drv", modelData.action === "gpu-setup" ? ["pkexec", sys.helper(), "gpu-setup"] : ["pkexec", sys.helper(), "install"].concat(modelData.missing)) }
                }
            }
        }
    }
}
