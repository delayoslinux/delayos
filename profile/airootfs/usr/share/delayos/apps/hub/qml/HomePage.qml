import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import QtQuick.Controls.Basic as C
import DelayUI
import DelaySys

// 홈: the PC picture (rendered once from the 3D model, assets/main.jpg) with the live temperatures next to its
// parts; pointing at a part shows its details (from hubback.live: real sensors). Under it: 오늘의 점검
// (hubback.checks), 시스템 상태 with the power mode / 게임 모드 switches and the restore point, 정리하기 and
// four live tiles. Live values: every 2 s while this page is shown in a visible window, nothing otherwise.
Flickable {
    id: page
    contentHeight: col.implicitHeight + 40
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    C.ScrollBar.vertical: C.ScrollBar { contentItem: Rectangle { implicitWidth: 4; radius: 2; color: Qt.rgba(0.5, 0.5, 0.5, 0.4) } }

    property var live: null
    property var st: null                  // hubback.status
    property var chk: null                 // hubback.checks
    property var clean: null               // hubback.clean_scan
    property int updates: -1               // storeback.updates (-1: not known yet)
    property var hist: ({ cpu: [], gpu: [], mem: [], disk: [] })
    readonly property bool active: visible && hub.shown
    readonly property var gpu: live && live.gpus && live.gpus.length ? live.gpus[live.gpus.length - 1] : null   // the last one: the dedicated card
    readonly property var rootDisk: live && live.disks && live.disks.length ? live.disks[0] : null

    function poll() {
        hub.call("hubback.live", [], function(r) {
            if (!r || r.error) return
            page.live = r
            var h = page.hist
            function push(a, v) { a.push(v); if (a.length > 60) a.shift() }
            push(h.cpu, r.cpu.use || 0)
            push(h.gpu, page.gpu && page.gpu.busy !== undefined ? page.gpu.busy : 0)
            push(h.mem, r.mem.total ? 100 * r.mem.used / r.mem.total : 0)
            var d = r.disks && r.disks.length ? r.disks[0] : null
            push(h.disk, d ? (d.read || 0) + (d.write || 0) : 0)
            page.hist = h
            spark.requestPaint()
        })
    }
    function loadStatus() { hub.call("hubback.status", [], function(r) { if (r && !r.error) page.st = r }) }
    function runChecks() { checking = true; hub.call("hubback.checks", [], function(r) { page.checking = false; if (r && r.items) page.chk = r }) }
    property bool checking: false
    function loadClean() { hub.call("hubback.clean_scan", [], function(r) { if (r && !r.error) page.clean = r }) }
    function loadUpdates() { hub.call("storeback.updates", [], function(r) { page.updates = Array.isArray(r) ? r.length : -2 }) }
    Timer { interval: 2000; repeat: true; running: page.active; triggeredOnStart: true; onTriggered: page.poll() }
    onActiveChanged: if (!active) hub.call("hubback.live_stop", [])
    Component.onCompleted: { loadStatus(); runChecks(); loadClean(); loadUpdates() }

    // privileged jobs (password prompt): restore point, package cache
    property string job: ""
    Connections {
        target: sys
        function onProcDone(id, code) {
            if (id === "hub-snap") { page.job = ""; toast.show(code === 0 ? qsTr("복원 지점을 만들었어요") : qsTr("복원 지점을 만들지 못했어요"), code === 0 ? "g:check" : "g:cross"); page.loadStatus(); page.runChecks() }
            else if (id === "hub-clean") { page.job = ""; toast.show(code === 0 ? qsTr("정리를 마쳤어요") : qsTr("패키지 캐시는 정리하지 못했어요"), code === 0 ? "g:check" : "g:cross"); page.loadClean(); page.runChecks() }
        }
    }
    function makeSnapshot() { if (job) return; job = "snap"; sys.spawn("hub-snap", ["pkexec", sys.helper(), "snapshot-create", qsTr("Delay Hub에서 만든 복원 지점")]) }
    function doClean() {
        if (job) return
        job = "clean"
        hub.call("hubback.clean_user", [], function(r) {
            if (page.clean && page.clean.pkg > 50 * 1048576) sys.spawn("hub-clean", ["pkexec", sys.helper(), "clean-cache"])
            else { page.job = ""; toast.show(qsTr("%1 정리했어요").arg(hub.fmtBytes(r && r.freed ? r.freed : 0)), "g:check"); page.loadClean() }
        })
    }

    function greet() {
        var h = new Date().getHours()
        return h < 5 ? qsTr("늦은 밤이에요") : h < 11 ? qsTr("좋은 아침이에요") : h < 17 ? qsTr("좋은 오후예요") : qsTr("좋은 저녁이에요")
    }
    function round(v) { return v === undefined || v === null ? "-" : Math.round(v) }
    function upText(s) { var h = Math.floor(s / 3600), m = Math.floor(s % 3600 / 60); return h > 0 ? qsTr("%1시간 %2분").arg(h).arg(m) : qsTr("%1분").arg(m) }

    Column {
        id: col
        x: 28; y: 22
        width: page.width - 56
        spacing: 16

        // ---- greeting ----
        Column {
            spacing: 3
            SText { text: page.greet(); font.pixelSize: 26; font.weight: Font.DemiBold }
            SText {
                role: "sub"; font.pixelSize: 13
                text: hub.ov ? [hub.ov.cpu, hub.ov.gpus.length ? hub.ov.gpus[hub.ov.gpus.length - 1].name : "", hub.ov.ramText,
                                "DelayOS " + (hub.ov.edition === "lite" ? "Lite" : "Full")].filter(function(x) { return x }).join("  ·  ") : " "
            }
        }

        // ---- hero: the PC picture with live callouts and hover details ----
        PcHero { id: hero; width: col.width; home: page }

        // ---- 오늘의 점검 + 시스템 상태 ----
        Row {
            width: col.width; spacing: 16
            Card {
                id: checkCard
                width: Math.floor((col.width - 16) * 0.58); height: Math.max(implicitHeight, statusCard.implicitHeight)
                readonly property var items: page.chk ? page.chk.items : []
                readonly property int okN: items.filter(function(i) { return i.ok }).length
                readonly property var warns: items.filter(function(i) { return i.warn })
                Column {
                    width: parent.width; spacing: 12
                    Item { width: parent.width; height: 28
                        SText { text: qsTr("오늘의 점검"); font.pixelSize: 16; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
                        SText { x: 110; role: "sub"; anchors.verticalCenter: parent.verticalCenter
                                text: page.chk ? qsTr("%1 · %2개 중 %3개 통과").arg(Qt.formatTime(new Date(page.chk.at * 1000), "hh:mm")).arg(checkCard.items.length).arg(checkCard.okN) : "" }
                        SButton { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; implicitHeight: 28; radius: 14
                                  icon: "view-refresh"; text: qsTr("다시 점검"); busy: page.checking; onClicked: page.runChecks() }
                    }
                    // the verdict in one line
                    Rectangle {
                        width: parent.width; height: 56; radius: Theme.rMd
                        color: checkCard.warns.length ? Qt.rgba(0.95, 0.62, 0.15, Theme.dark ? 0.12 : 0.10) : Qt.rgba(0.24, 0.86, 0.59, Theme.dark ? 0.10 : 0.10)
                        border.width: 1; border.color: checkCard.warns.length ? Qt.rgba(0.95, 0.62, 0.15, 0.35) : Qt.rgba(0.24, 0.86, 0.59, 0.3)
                        Row { x: 14; anchors.verticalCenter: parent.verticalCenter; spacing: 12
                            Rectangle { width: 30; height: 30; radius: 15; anchors.verticalCenter: parent.verticalCenter
                                color: checkCard.warns.length ? "#F2A03D" : "#3DDC97"
                                SIcon { anchors.centerIn: parent; name: checkCard.warns.length ? "dialog-warning" : "g:check"; size: 15; tint: "#08110c" } }
                            Column { anchors.verticalCenter: parent.verticalCenter; spacing: 1
                                SText { font.pixelSize: 14; font.weight: Font.DemiBold
                                        text: page.checking && !page.chk ? qsTr("점검하는 중…") : checkCard.warns.length ? qsTr("확인이 필요한 게 %1개 있어요").arg(checkCard.warns.length) : qsTr("지금 이 PC를 느리게 하는 건 없어요") }
                                SText { role: "sub"; text: qsTr("실제 센서와 시스템 값으로 %1개 확인").arg(checkCard.items.length) } }
                        }
                    }
                    Flow {
                        width: parent.width; spacing: 8
                        Repeater {
                            model: checkCard.items
                            Rectangle {
                                id: chip
                                height: 30; radius: 15; width: chRow.implicitWidth + 22
                                color: chma.containsMouse ? Theme.hoverStrong : Theme.hover
                                border.width: 1; border.color: modelData.warn ? Qt.rgba(0.95, 0.62, 0.15, 0.5) : Theme.rim
                                Row { id: chRow; anchors.centerIn: parent; spacing: 6
                                    SIcon { name: modelData.warn ? "dialog-warning" : modelData.ok ? "g:check" : "dialog-information"; size: 12
                                            tint: modelData.warn ? "#F2A03D" : modelData.ok ? Theme.success : Theme.text3; anchors.verticalCenter: parent.verticalCenter }
                                    SText { text: modelData.title; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter } }
                                MouseArea { id: chma; anchors.fill: parent; hoverEnabled: true }
                                C.ToolTip.visible: chma.containsMouse; C.ToolTip.delay: 250; C.ToolTip.text: modelData.detail
                            }
                        }
                    }
                    // what to look at, with the fix where there is one
                    Repeater {
                        model: checkCard.warns
                        Rectangle {
                            width: parent.width; height: 50; radius: Theme.rSm; color: Theme.hover
                            Column { x: 14; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 150; spacing: 1
                                SText { text: modelData.title; font.weight: Font.DemiBold; width: parent.width }
                                SText { role: "sub"; text: modelData.detail; width: parent.width } }
                            SButton {
                                visible: !!modelData.fix; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                                implicitHeight: 30; radius: 15; kind: "accent"
                                text: modelData.fix === "snapshot" ? qsTr("만들기") : modelData.fix === "clean" ? qsTr("정리") : modelData.fix === "drivers" ? qsTr("드라이버") : qsTr("설정 열기")
                                busy: (modelData.fix === "snapshot" && page.job === "snap") || (modelData.fix === "clean" && page.job === "clean")
                                onClicked: {
                                    if (modelData.fix === "snapshot") page.makeSnapshot()
                                    else if (modelData.fix === "clean") page.doClean()
                                    else if (modelData.fix === "drivers") sys.detach(["delay-drivers"])
                                    else if (modelData.fix === "display") sys.detach(["kcmshell6", "kcm_kscreen"])
                                }
                            }
                        }
                    }
                }
            }
            Card {
                id: statusCard
                width: col.width - 16 - checkCard.width; height: Math.max(implicitHeight, checkCard.implicitHeight)
                Column {
                    width: parent.width; spacing: 4
                    Item { width: parent.width; height: 30
                        SText { text: qsTr("시스템 상태"); font.pixelSize: 16; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter } }
                    KV { k: qsTr("커널"); v: page.st ? page.st.kernel : "…" }
                    KV { k: qsTr("스케줄러"); v: page.st ? page.st.scheduler + (page.st.schedNote ? " · " + page.st.schedNote : "") : "…" }
                    KV { k: qsTr("켜진 지"); v: page.live ? page.upText(page.live.uptime) : "…" }
                    KV { k: qsTr("업데이트"); v: page.updates === -1 ? qsTr("확인하는 중…") : page.updates === -2 ? qsTr("확인하지 못함") : page.updates === 0 ? qsTr("최신") : qsTr("%1개 있어요").arg(page.updates)
                         action: page.updates > 0 ? qsTr("업데이트") : ""; onAct: { hub.page = "apps"; hub.handleArgs(["--apps", "--installed"]) } }
                    KV { k: qsTr("복원 지점"); v: !page.st ? "…" : !page.st.snapshots.on ? qsTr("꺼져 있어요") : page.st.snapshots.last ? Qt.formatDateTime(new Date(page.st.snapshots.last * 1000), "MM/dd hh:mm") + qsTr(" · %1개").arg(page.st.snapshots.count) : qsTr("아직 없어요")
                         action: page.st && page.st.snapshots.on ? qsTr("만들기") : ""; busy: page.job === "snap"; onAct: page.makeSnapshot() }
                    Rectangle { width: parent.width; height: 1; color: Theme.divider; opacity: 0.8 }
                    Item { width: parent.width; height: 8 }
                    SText { text: qsTr("전원 모드"); role: "sub" }
                    Row {
                        spacing: 6
                        Repeater {
                            model: [{ id: "performance", t: qsTr("최고 성능") }, { id: "balanced", t: qsTr("균형") }, { id: "saver", t: qsTr("절전") }]
                            Rectangle {
                                id: pm
                                readonly property bool sel: page.st && page.st.perfmode === modelData.id
                                width: (statusCard.width - 44 - 12) / 3; height: 34; radius: 17
                                color: sel ? Theme.accent : pmma.containsMouse ? Theme.hoverStrong : Theme.hover
                                SText { anchors.centerIn: parent; text: modelData.t; font.pixelSize: 12; font.weight: pm.sel ? Font.DemiBold : Font.Normal; color: pm.sel ? Theme.textOnAccent : Theme.text1 }
                                MouseArea { id: pmma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: { if (pm.sel || !page.st) return; var s = Object.assign({}, page.st); s.perfmode = modelData.id; page.st = s
                                        hub.call("hubback.set_perfmode", [modelData.id], function(r) { if (!r || !r.ok) toast.show(qsTr("전원 모드를 바꾸지 못했어요"), "g:cross"); page.loadStatus() }) } }
                            }
                        }
                    }
                    Item { width: parent.width; height: 6 }
                    Item {
                        width: parent.width; height: 44
                        Column { anchors.verticalCenter: parent.verticalCenter
                            SText { text: qsTr("게임 모드"); font.weight: Font.DemiBold }
                            SText { role: "sub"; text: qsTr("게임에 CPU·메모리를 몰아주고 효과를 잠시 꺼요") } }
                        SToggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; showLabel: false
                                  checked: !!(page.st && page.st.gamemode)
                                  onToggled: (on) => hub.call("hubback.set_gamemode", [on], function(r) { if (!r || !r.ok) toast.show(qsTr("게임 모드를 바꾸지 못했어요"), "g:cross"); page.loadStatus() }) }
                    }
                    SText { width: parent.width; role: "muted"; font.pixelSize: 11; wrapMode: Text.Wrap; elide: Text.ElideNone; topPadding: 6
                            text: qsTr("커널·지연·게임 최적화는 설치할 때 이미 적용돼 있어요. 여기서는 상태를 보여 주고, 필요한 것만 바꿔요.") }
                }
            }
        }

        // ---- 정리하기 + live tiles ----
        Row {
            width: col.width; spacing: 16
            Card {
                id: cleanCard
                width: Math.floor((col.width - 16) * 0.34); height: tiles.height
                Column {
                    width: parent.width; spacing: 8
                    SText { text: qsTr("정리하기"); font.pixelSize: 16; font.weight: Font.DemiBold }
                    SText { width: parent.width; role: "sub"; wrapMode: Text.Wrap; elide: Text.ElideNone
                            text: !page.clean ? qsTr("살펴보는 중…") : qsTr("앱 캐시 %1 · 이전 패키지 %2").arg(hub.fmtBytes(page.clean.user)).arg(hub.fmtBytes(page.clean.pkg)) }
                    SText { text: page.clean ? hub.fmtBytes(page.clean.total) : ""; font.pixelSize: 30; font.weight: Font.DemiBold; color: Theme.accentText }
                    SText { width: parent.width; role: "muted"; font.pixelSize: 11; wrapMode: Text.Wrap; elide: Text.ElideNone
                            text: qsTr("썸네일·브라우저 캐시와 쓰지 않는 이전 버전 패키지만 지워요. 문서와 휴지통은 건드리지 않아요.") }
                    SButton { kind: "accent"; implicitHeight: 32; radius: 16; icon: "edit-clear-all"; text: qsTr("정리")
                              enabled: !!page.clean && page.clean.total > 1048576; busy: page.job === "clean"; onClicked: page.doClean() }
                }
            }
            Card {
                id: tiles
                width: col.width - 16 - cleanCard.width; height: 214
                Column {
                    width: parent.width; spacing: 10
                    Row { spacing: 8
                        SText { text: qsTr("실시간"); font.pixelSize: 16; font.weight: Font.DemiBold }
                        Rectangle { width: 7; height: 7; radius: 3.5; color: "#3DDC97"; anchors.verticalCenter: parent.verticalCenter
                            SequentialAnimation on opacity { running: page.active && Theme.motion > 0; loops: Animation.Infinite
                                NumberAnimation { to: 0.3; duration: 900 } NumberAnimation { to: 1; duration: 900 } } }
                        SText { role: "sub"; text: qsTr("2초마다"); anchors.verticalCenter: parent.verticalCenter } }
                    Item {
                        width: parent.width; height: 150
                        Canvas {
                            id: spark
                            anchors.fill: parent
                            renderStrategy: Canvas.Cooperative
                            readonly property var keys: ["cpu", "gpu", "mem", "disk"]
                            onPaint: {
                                var c = getContext("2d"); c.reset()
                                var w = (width - 30) / 4
                                for (var i = 0; i < 4; i++) {
                                    var a = page.hist[keys[i]], x0 = i * (w + 10), top = 58, hh = height - top - 4
                                    if (!a || a.length < 2) continue
                                    var mx = keys[i] === "disk" ? Math.max(5, Math.max.apply(null, a)) : 100
                                    c.beginPath()
                                    for (var j = 0; j < a.length; j++) {
                                        var x = x0 + w * j / 59, y = top + hh - hh * Math.min(1, a[j] / mx)
                                        if (j === 0) c.moveTo(x, y); else c.lineTo(x, y)
                                    }
                                    c.strokeStyle = Theme.accent; c.lineWidth = 1.6; c.stroke()
                                    c.lineTo(x0 + w * (a.length - 1) / 59, top + hh); c.lineTo(x0, top + hh); c.closePath()
                                    var g = c.createLinearGradient(0, top, 0, top + hh)
                                    g.addColorStop(0, Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.30)); g.addColorStop(1, Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0))
                                    c.fillStyle = g; c.fill()
                                }
                            }
                        }
                        Row {
                            spacing: 10
                            Repeater {
                                model: [
                                    { t: qsTr("프로세서"), v: page.live ? page.round(page.live.cpu.use) + "%" : "-", s: page.live && page.live.cpu.temp ? page.round(page.live.cpu.temp) + "°  ·  " + (page.live.cpu.mhz / 1000).toFixed(2) + " GHz" : "" },
                                    { t: qsTr("그래픽"), v: page.gpu && page.gpu.busy !== undefined ? page.round(page.gpu.busy) + "%" : "-", s: page.gpu ? (page.gpu.temp ? page.round(page.gpu.temp) + "°" : "") + (page.gpu.power ? "  ·  " + page.round(page.gpu.power) + " W" : "") : "" },
                                    { t: qsTr("메모리"), v: page.live ? hub.fmtBytes(page.live.mem.used) : "-", s: page.live ? qsTr("%1 중").arg(hub.fmtBytes(page.live.mem.total)) : "" },
                                    { t: qsTr("디스크"), v: page.rootDisk ? ((page.rootDisk.read || 0) + (page.rootDisk.write || 0)).toFixed(1) + " MB/s" : "-", s: page.rootDisk ? qsTr("%1 / %2 사용").arg(hub.fmtBytes(page.rootDisk.used)).arg(hub.fmtBytes(page.rootDisk.size)) : "" }
                                ]
                                Column {
                                    width: (tiles.width - 44 - 30) / 4; spacing: 1
                                    SText { text: modelData.t; role: "sub" }
                                    SText { text: modelData.v; font.pixelSize: 20; font.weight: Font.DemiBold }
                                    SText { text: modelData.s; role: "muted"; font.pixelSize: 11; width: parent.width }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- small parts ----
    component Card: Rectangle {
        default property alias body: inner.data
        implicitHeight: inner.childrenRect.height + 40
        radius: Theme.rLg; color: Theme.card; border.width: 1; border.color: Theme.rim
        Item { id: inner; x: 22; y: 20; width: parent.width - 44; height: childrenRect.height }
    }
    component KV: Item {
        id: kv
        property string k
        property string v
        property string action: ""
        property bool busy: false
        signal act()
        width: parent ? parent.width : 0; height: 34
        SText { text: kv.k; role: "sub"; anchors.verticalCenter: parent.verticalCenter }
        SText { x: 92; width: parent.width - 92 - (kv.action ? 96 : 0); text: kv.v; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
        SButton { visible: kv.action !== ""; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; implicitHeight: 28; radius: 14
                  text: kv.action; busy: kv.busy; onClicked: kv.act() }
    }
}
