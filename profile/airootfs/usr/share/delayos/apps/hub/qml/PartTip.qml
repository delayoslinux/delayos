import QtQuick
import DelayUI

// Details of one part of the PC picture, built from the live sample (hubback.live), the static overview
// (hubback.overview) and the status (hubback.status). Only real values: a sensor that is not there is said so.
Rectangle {
    id: tip
    property string key: ""
    property var home: null
    readonly property var lv: home ? home.live : null
    readonly property var ov: hub.ov
    readonly property var d: key ? build(key) : null
    width: 330; height: body.implicitHeight + 28
    radius: 14
    color: Qt.rgba(0.04, 0.06, 0.13, 0.96)
    border.width: 1; border.color: Qt.rgba(0.49, 0.58, 1, 0.45)

    function n0(v) { return v === undefined || v === null ? null : Math.round(v) }
    function row(k, v, bar, max, warnAt) { return { k: k, v: v, bar: bar === undefined ? -1 : bar, max: max || 100, warn: warnAt || 2 } }
    function build(k) {
        var r = [], t = "", s = "", ic = "", temp = null, cores = null
        if (k === "cpu") {
            ic = "CPU"; t = ov ? ov.cpu : qsTr("프로세서"); s = ov ? qsTr("%1코어 %2스레드").arg(ov.cores).arg(ov.threads) : ""
            if (lv) {
                temp = n0(lv.cpu.temp)
                if (temp !== null) r.push(row(qsTr("온도"), temp + "°", temp, 95, 0.85))
                r.push(row(qsTr("평균 클럭"), (lv.cpu.mhz / 1000).toFixed(2) + " GHz"))
                r.push(row(qsTr("가장 빠른 코어"), (lv.cpu.maxMhz / 1000).toFixed(2) + " GHz"))
                r.push(row(qsTr("사용률"), lv.cpu.use + "%", lv.cpu.use, 100))
                if (lv.cpu.power !== null && lv.cpu.power !== undefined) r.push(row(qsTr("전력"), lv.cpu.power + " W"))
                cores = lv.cpu.cores
            }
            if (home && home.st) r.push(row(qsTr("스케줄러"), home.st.scheduler + (home.st.governor ? " · " + home.st.governor : "")))
        } else if (k === "gpu") {
            var g = home ? home.gpu : null
            ic = "GPU"; t = g ? g.name : qsTr("그래픽카드"); s = g ? (g.driver === "nvidia" ? "NVIDIA " + (g.version || "") : g.driver || "") : ""
            if (g) {
                temp = n0(g.temp)
                if (temp !== null) r.push(row(qsTr("코어 온도"), temp + "°", temp, 90, 0.85))
                if (g.hotspot) r.push(row(qsTr("핫스팟"), n0(g.hotspot) + "°"))
                if (g.memtemp) r.push(row(qsTr("메모리 온도"), n0(g.memtemp) + "°"))
                if (g.sclk) r.push(row(qsTr("코어 클럭"), hub.fmtNum(g.sclk) + " MHz"))
                if (g.mclk) r.push(row(qsTr("메모리 클럭"), hub.fmtNum(g.mclk) + " MHz"))
                if (g.busy !== undefined) r.push(row(qsTr("사용률"), g.busy + "%", g.busy, 100))
                if (g.power) r.push(row(qsTr("전력"), Math.round(g.power) + " W"))
                if (g.vram) r.push(row("VRAM", hub.fmtBytes(g.vram[0]) + " / " + hub.fmtBytes(g.vram[1]), g.vram[0], g.vram[1], 0.9))
                if (g.fanpct !== undefined) r.push(row(qsTr("팬"), g.fanpct + "%" + (g.fan ? " · " + hub.fmtNum(g.fan) + " RPM" : "")))
            }
        } else if (k === "ram") {
            ic = "RAM"; t = ov ? ov.ramText : qsTr("메모리"); s = ov && ov.ramSpeed ? ov.ramSpeed + " MT/s" : ""
            if (lv) {
                r.push(row(qsTr("사용 중"), hub.fmtBytes(lv.mem.used) + " / " + hub.fmtBytes(lv.mem.total), lv.mem.used, lv.mem.total, 0.9))
                r.push(row(qsTr("여유"), hub.fmtBytes(lv.mem.avail)))
                if (lv.mem.zramSize) r.push(row(qsTr("압축 메모리 (zram)"), hub.fmtBytes(lv.mem.zram[0]) + qsTr(" 저장 · %1 중").arg(hub.fmtBytes(lv.mem.zramSize))))
                if (lv.mem.swapUsed > 0) r.push(row(qsTr("스왑 사용"), hub.fmtBytes(lv.mem.swapUsed)))
            }
        } else if (k === "ssd") {
            var dk = home ? home.rootDisk : null
            ic = "SSD"; t = dk ? dk.model : qsTr("디스크"); s = dk ? dk.kind + " · " + hub.fmtBytes(dk.size) : ""
            if (dk) {
                if (dk.temp) { temp = n0(dk.temp); r.push(row(qsTr("온도"), temp + "°", temp, 80, 0.85)) }
                r.push(row(qsTr("사용 중"), hub.fmtBytes(dk.used) + " / " + hub.fmtBytes(dk.size), dk.used, dk.size, 0.92))
                if (dk.read !== undefined) r.push(row(qsTr("읽기"), dk.read + " MB/s"))
                if (dk.write !== undefined) r.push(row(qsTr("쓰기"), dk.write + " MB/s"))
            }
            if (lv && lv.disks.length > 1) r.push(row(qsTr("다른 디스크"), qsTr("%1개").arg(lv.disks.length - 1)))
        } else if (k === "mobo") {
            ic = "MB"; t = ov && ov.board ? ov.board : qsTr("메인보드"); s = ov && ov.bios ? "BIOS " + ov.bios : ""
            if (lv) for (var i = 0; i < lv.board.length; i++) r.push(row(lv.board[i].label, lv.board[i].temp + "°"))
            if (!r.length) r.push(row(qsTr("센서"), qsTr("읽을 수 있는 온도 센서가 없어요")))
        } else if (k === "cooler" || k === "fans") {
            ic = k === "cooler" ? "AIO" : "FAN"; t = k === "cooler" ? qsTr("CPU 쿨러") : qsTr("케이스 팬"); s = lv ? qsTr("팬 %1개 읽는 중").arg(lv.fans.length) : ""
            if (lv) {
                if (k === "cooler" && lv.cpu.temp) { temp = n0(lv.cpu.temp); r.push(row(qsTr("CPU 온도"), temp + "°", temp, 95, 0.85)) }
                var fl = lv.fans.filter(function(f) { return (k === "cooler") === /pump|aio|cpu/i.test(f.label) })
                for (var j = 0; j < fl.length && j < 8; j++) r.push(row(fl[j].label, hub.fmtNum(fl[j].rpm) + " RPM"))
                if (!fl.length) r.push(row(qsTr("팬"), qsTr("메인보드가 팬 속도를 알려 주지 않아요")))
            }
        } else if (k === "psu") {
            ic = "PSU"; t = qsTr("파워 서플라이"); s = qsTr("전원 공급 장치에는 센서가 없어 추정값이에요")
            var w = 0, known = false
            if (lv && lv.cpu.power) { w += lv.cpu.power; known = true }
            var gg = home ? home.gpu : null
            if (gg && gg.power) { w += gg.power; known = true }
            r.push(row(qsTr("CPU + 그래픽카드"), known ? Math.round(w) + " W" : qsTr("알 수 없음")))
            if (known) r.push(row(qsTr("PC 전체 (대략)"), "~" + Math.round(w * 1.25 + 25) + " W"))
        } else {
            ic = "PC"; t = ov ? ov.host : "PC"; s = ov ? "DelayOS " + (ov.edition === "lite" ? "Lite" : "Full") + " · " + ov.kernel : ""
            if (lv) {
                r.push(row(qsTr("켜진 지"), home.upText(lv.uptime)))
                if (lv.cpu.temp) r.push(row(qsTr("CPU 온도"), n0(lv.cpu.temp) + "°"))
                r.push(row(qsTr("팬"), qsTr("%1개").arg(lv.fans.length)))
            }
        }
        return { ic: ic, t: t, s: s, temp: temp, rows: r, cores: cores }
    }

    Column {
        id: body
        x: 14; y: 14; width: tip.width - 28; spacing: 10
        Row {
            width: parent.width; spacing: 10
            Rectangle { width: 38; height: 38; radius: 10; color: Qt.rgba(0.3, 0.42, 1, 0.22); border.width: 1; border.color: Qt.rgba(0.49, 0.58, 1, 0.5)
                Text { anchors.centerIn: parent; text: tip.d ? tip.d.ic : ""; color: "#c9d4ff"; font.pixelSize: 11; font.weight: Font.Bold; font.family: Theme.font } }
            Column { width: parent.width - 38 - 10 - (tempPill.visible ? tempPill.width + 10 : 0); spacing: 1; anchors.verticalCenter: parent.verticalCenter
                Text { width: parent.width; elide: Text.ElideRight; text: tip.d ? tip.d.t : ""; color: "white"; font.pixelSize: 14; font.weight: Font.DemiBold; font.family: Theme.font }
                Text { width: parent.width; elide: Text.ElideRight; text: tip.d ? tip.d.s : ""; color: "#8d9bc4"; font.pixelSize: 11; font.family: Theme.font } }
            Rectangle { id: tempPill; visible: !!(tip.d && tip.d.temp !== null); width: tpT.implicitWidth + 16; height: 26; radius: 13; anchors.verticalCenter: parent.verticalCenter
                color: tip.d && tip.d.temp > 80 ? "#7a3a12" : Qt.rgba(0.24, 0.86, 0.59, 0.16)
                Text { id: tpT; anchors.centerIn: parent; text: tip.d && tip.d.temp !== null ? tip.d.temp + "°" : ""; color: tip.d && tip.d.temp > 80 ? "#ffcf9c" : "#7ff0be"; font.pixelSize: 13; font.weight: Font.Bold; font.family: Theme.font } }
        }
        Rectangle { width: parent.width; height: 1; color: Qt.rgba(1, 1, 1, 0.08) }
        Column {
            width: parent.width; spacing: 6
            Repeater {
                model: tip.d ? tip.d.rows : []
                Column {
                    width: parent.width; spacing: 3
                    Item { width: parent.width; height: 17
                        Text { text: modelData.k; color: "#8d9bc4"; font.pixelSize: 12; font.family: Theme.font; width: parent.width * 0.5; elide: Text.ElideRight }
                        Text { anchors.right: parent.right; text: modelData.v; color: "#e7ecff"; font.pixelSize: 12; font.weight: Font.DemiBold; font.family: Theme.font
                               width: Math.min(implicitWidth, parent.width * 0.6); elide: Text.ElideLeft; horizontalAlignment: Text.AlignRight } }
                    Rectangle { visible: modelData.bar >= 0; width: parent.width; height: 4; radius: 2; color: Qt.rgba(1, 1, 1, 0.08)
                        Rectangle { height: parent.height; radius: 2; width: parent.width * Math.max(0, Math.min(1, modelData.bar / modelData.max))
                                    color: modelData.bar / modelData.max > modelData.warn ? "#ffb34d" : "#5b7cff" } }
                }
            }
        }
        // per-thread clocks and use (CPU only)
        Text { visible: !!(tip.d && tip.d.cores); text: qsTr("스레드별 클럭 · 사용률"); color: "#9fb2ff"; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: Theme.font }
        Grid {
            visible: !!(tip.d && tip.d.cores)
            width: parent.width
            columns: tip.d && tip.d.cores && tip.d.cores.length > 16 ? 8 : 4
            spacing: 3
            Repeater {
                model: tip.d && tip.d.cores ? tip.d.cores.slice(0, 64) : []
                Rectangle {
                    width: (body.width - 3 * (parent.columns - 1)) / parent.columns; height: 30; radius: 5
                    color: Qt.rgba(1, 1, 1, 0.04)
                    Text { x: 4; y: 2; text: index; color: "#6f7da8"; font.pixelSize: 8; font.family: Theme.font }
                    Text { anchors.right: parent.right; anchors.rightMargin: 4; y: 2; text: (modelData.mhz / 1000).toFixed(1); color: "#dfe6ff"; font.pixelSize: 10; font.weight: Font.DemiBold; font.family: Theme.font }
                    Rectangle { x: 4; y: 22; width: parent.width - 8; height: 3; radius: 1.5; color: Qt.rgba(1, 1, 1, 0.08)
                        Rectangle { height: 3; radius: 1.5; width: parent.width * modelData.use / 100; color: "#5b7cff" } }
                }
            }
        }
    }
}
