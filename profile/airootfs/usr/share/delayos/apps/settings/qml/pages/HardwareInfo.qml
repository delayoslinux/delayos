// 하는 일: 설정 › 시스템 › 정보 › 자세한 하드웨어 정보 페이지예요. 프로세서, 메모리, 그래픽, 저장 장치, 마더보드, PCI·USB 장치,
// 온도·팬 센서를 보여 주고, 요약을 클립보드로 복사해요. (12-10: KDE의 kinfocenter 창 대신)
// 부르는 곳: 정보 페이지의 "자세한 하드웨어 정보" (registry.js의 hwinfo).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

SPage {
    id: pg
    property var h: ({})
    property var vk: []
    property var sens: []
    property int sensN: 0
    readonly property var cpu: h.cpu || ({})
    readonly property var mem: h.mem || ({})
    readonly property var usbClass: ({ "01": qsTr("오디오"), "02": qsTr("통신"), "03": qsTr("입력 장치"), "06": qsTr("이미지"),
                                       "07": qsTr("프린터"), "08": qsTr("저장 장치"), "09": qsTr("허브"), "0a": qsTr("통신"),
                                       "0b": qsTr("스마트 카드"), "0e": qsTr("카메라"), "e0": qsTr("무선") })
    function refresh() {
        win.call("sb.hwinfo.summary", [], function(r) {
            if (!r || r.error) return
            pg.h = r
            // vulkaninfo loads every driver: asked once, after the rest is on screen
            if (pg.vk.length === 0) win.call("sb.hwinfo.vulkan", [], function(v) { if (v && !v.error) pg.vk = v.devices || [] })
        })
        loadSensors()
    }
    function loadSensors() { win.call("sb.hwinfo.sensors", [], function(r) { if (r && !r.error) { pg.sens = r; pg.sensN = r.length } }) }
    // refresh the sensors only while this page is shown and the window is active
    Timer { interval: 2000; repeat: true; running: pg.visible && Qt.application.state === Qt.ApplicationActive && pg.sensN > 0; onTriggered: pg.loadSensors() }

    function mhz(v) { return v >= 1000 ? (v / 1000).toFixed(2) + " GHz" : v + " MHz" }
    function cacheText() { return (pg.cpu.cache || []).map(function(c) { return c.name + " " + c.total + (c.count > 1 ? " (" + c.count + " × " + c.each + ")" : "") }).join(", ") }
    function slotText(s) {
        if (s.empty) return qsTr("비어 있음")
        return [s.size, s.type, s.speed ? s.speed + " MT/s" : "", s.form, s.maker, s.part].filter(function(x) { return x && x !== "Unknown" }).join(" · ")
    }
    function sensorText(it) {
        return it.kind === "fan" ? it.value + " RPM" : it.value.toFixed(1) + " °C" + (it.crit ? "  (" + qsTr("위험 %1 °C").arg(it.crit) + ")" : "")
    }
    function copyAll() {
        var c = pg.cpu, m = pg.mem, b = pg.h.board || {}, L = []
        L.push(qsTr("[프로세서]"), c.model + " · " + qsTr("%1코어 %2스레드").arg(c.cores).arg(c.threads) + (c.maxMHz ? " · " + qsTr("최대 ") + mhz(c.maxMHz) : ""))
        if (cacheText()) L.push(qsTr("캐시: ") + cacheText())
        L.push("", qsTr("[메모리]"), qsTr("설치된 메모리: ") + m.total)
        ;(m.slots || []).forEach(function(s) { L.push(s.slot + ": " + slotText(s)) })
        L.push("", qsTr("[그래픽]"))
        ;(pg.h.gpus || []).forEach(function(g) { L.push(g.name + (g.driver ? " (" + g.driver + ")" : "") + (g.vram ? " · " + g.vram : "")) })
        pg.vk.forEach(function(v) { L.push("Vulkan " + v.apiVersion + " · " + v.deviceName + " · " + (v.driverName || "") + " " + (v.driverInfo || "")) })
        L.push("", qsTr("[저장 장치]"))
        ;(pg.h.disks || []).forEach(function(d) { L.push(d.name + ": " + (d.model || "") + " · " + d.size + " · " + d.kind) })
        L.push("", qsTr("[마더보드]"), (b.board_vendor || "") + " " + (b.board_name || ""), "BIOS: " + (b.bios_vendor || "") + " " + (b.bios_version || "") + " (" + (b.bios_date || "") + ")")
        L.push("", qsTr("[PCI 장치]"))
        ;(pg.h.pci || []).forEach(function(d) { L.push(d.slot + " " + d.cls + ": " + d.vendor + " " + d.device + (d.driver ? " [" + d.driver + "]" : "")) })
        L.push("", qsTr("[USB 장치]"))
        ;(pg.h.usb || []).forEach(function(u) { if (!u.root) L.push(u.id + " " + u.name) })
        if (pg.sens.length) {
            L.push("", qsTr("[센서]"))
            pg.sens.forEach(function(s) { s.items.forEach(function(it) { L.push(s.chip + " " + it.label + ": " + sensorText(it)) }) })
        }
        clip.text = L.join("\n"); clip.selectAll(); clip.copy()
        win.toast(qsTr("클립보드에 복사했습니다"))
    }
    TextEdit { id: clip; visible: false }

    component InfoLine: RowLayout {
        property string k; property string v
        visible: v !== ""
        Layout.fillWidth: true; Layout.leftMargin: 48; spacing: 12
        SText { text: k; role: "sub"; font.pixelSize: 13; Layout.preferredWidth: 140 }
        SText { text: v; font.pixelSize: 13; Layout.fillWidth: true; wrapMode: Text.Wrap }
    }

    RowLayout {
        Layout.fillWidth: true; Layout.bottomMargin: 8
        SText { role: "sub"; Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("이 PC의 부품과 연결된 장치입니다. 문의할 때 '복사'로 붙여 넣을 수 있습니다.") }
        SButton { text: qsTr("복사"); enabled: !!pg.h.cpu; onClicked: pg.copyAll() }
    }

    SExpander {
        key: "hw-cpu"; icon: "cpu"; title: qsTr("프로세서"); subtitle: pg.cpu.model || ""
        InfoLine { k: qsTr("코어"); v: pg.cpu.threads ? qsTr("%1코어 %2스레드").arg(pg.cpu.cores).arg(pg.cpu.threads) + (pg.cpu.sockets > 1 ? " · " + qsTr("CPU %1개").arg(pg.cpu.sockets) : "") : "" }
        InfoLine { k: qsTr("클럭"); v: pg.cpu.maxMHz ? pg.mhz(pg.cpu.minMHz) + " – " + pg.mhz(pg.cpu.maxMHz) : "" }
        InfoLine { k: qsTr("캐시"); v: pg.cacheText() }
        InfoLine { k: qsTr("명령어 확장"); v: (pg.cpu.ext || []).join(", ") + (pg.cpu.level ? "  ·  " + pg.cpu.level : "") }
        InfoLine { k: qsTr("가상화"); v: pg.cpu.virt || "" }
        InfoLine { k: qsTr("주파수 드라이버"); v: pg.cpu.driver ? pg.cpu.driver + (pg.cpu.governor ? " · " + pg.cpu.governor : "") : "" }
        InfoLine { k: qsTr("마이크로코드"); v: pg.cpu.microcode || "" }
    }
    Item { height: 4; Layout.fillWidth: true }
    SExpander {
        key: "hw-mem"; icon: "media-flash"; title: qsTr("메모리"); subtitle: pg.mem.total ? qsTr("%1 설치됨").arg(pg.mem.total) : ""
        InfoLine { k: qsTr("사용 가능"); v: pg.mem.avail || "" }
        InfoLine { k: qsTr("스왑"); v: pg.mem.swap || "" }
        InfoLine { k: qsTr("최대 용량"); v: pg.mem.maxCap || "" }
        Repeater {
            model: pg.mem.slots || []
            InfoLine { required property var modelData; k: modelData.slot; v: pg.slotText(modelData) }
        }
        InfoLine { k: qsTr("메모리 슬롯"); v: (pg.mem.slots || []).length === 0 && pg.mem.total ? qsTr("이 PC는 슬롯 정보를 알려 주지 않습니다") : "" }
        InfoLine { k: qsTr("빈 슬롯"); v: (pg.mem.emptySlots || 0) > 0 ? qsTr("%1개").arg(pg.mem.emptySlots) : "" }
    }
    Item { height: 4; Layout.fillWidth: true }
    SExpander {
        key: "hw-gpu"; icon: "video-display"; title: qsTr("그래픽"); subtitle: (pg.h.gpus || []).map(function(g) { return g.name }).join(", ")
        Repeater {
            model: pg.h.gpus || []
            InfoLine { required property var modelData; k: modelData.boot ? qsTr("주 그래픽") : qsTr("그래픽")
                v: modelData.name + "\n" + qsTr("드라이버: ") + (modelData.driver || qsTr("없음")) + (modelData.vram ? " · VRAM " + modelData.vram : "") }
        }
        Repeater {
            model: pg.vk
            InfoLine { required property var modelData; k: "Vulkan " + (modelData.apiVersion || "")
                v: modelData.deviceName + "\n" + (modelData.driverName || "") + " " + (modelData.driverInfo || "") }
        }
    }
    Item { height: 4; Layout.fillWidth: true }
    SExpander {
        key: "hw-disk"; icon: "drive-harddisk"; title: qsTr("저장 장치"); subtitle: qsTr("디스크 %1개").arg((pg.h.disks || []).length)
        Repeater {
            model: pg.h.disks || []
            InfoLine { required property var modelData; k: modelData.name
                v: (modelData.model || qsTr("이름 없음")) + " · " + modelData.size + " · " + modelData.kind + (modelData.removable ? " · " + qsTr("이동식") : "") }
        }
    }
    Item { height: 4; Layout.fillWidth: true }
    SExpander {
        key: "hw-board"; icon: "computer"; title: qsTr("마더보드 및 펌웨어"); expanded: false
        subtitle: pg.h.board ? ((pg.h.board.board_vendor || "") + " " + (pg.h.board.board_name || "")).trim() : ""
        InfoLine { k: qsTr("제조사"); v: pg.h.board ? pg.h.board.sys_vendor || "" : "" }
        InfoLine { k: qsTr("모델"); v: pg.h.board ? pg.h.board.product_name || "" : "" }
        InfoLine { k: qsTr("마더보드"); v: pg.h.board ? ((pg.h.board.board_vendor || "") + " " + (pg.h.board.board_name || "")).trim() : "" }
        InfoLine { k: "BIOS"; v: pg.h.board && pg.h.board.bios_version ? (pg.h.board.bios_vendor || "") + " " + pg.h.board.bios_version + " (" + (pg.h.board.bios_date || "") + ")" : "" }
        InfoLine { k: qsTr("부팅 방식"); v: pg.h.cpu ? (pg.h.efi ? "UEFI" : qsTr("레거시 BIOS")) : "" }
    }
    Item { height: 4; Layout.fillWidth: true }
    SExpander {
        key: "hw-pci"; icon: "view-list-details"; title: qsTr("PCI 장치"); expanded: false
        subtitle: qsTr("장치 %1개").arg((pg.h.pci || []).length)
        Repeater {
            model: pg.h.pci || []
            InfoLine { required property var modelData; Layout.leftMargin: 0; k: modelData.cls
                v: modelData.vendor + " " + modelData.device + (modelData.driver ? "  [" + modelData.driver + "]" : "") }
        }
    }
    Item { height: 4; Layout.fillWidth: true }
    SExpander {
        key: "hw-usb"; icon: "drive-removable-media-usb"; title: qsTr("USB 장치"); expanded: false
        subtitle: qsTr("장치 %1개").arg((pg.h.usb || []).filter(function(u) { return !u.root }).length)
        Repeater {
            model: (pg.h.usb || []).filter(function(u) { return !u.root })
            InfoLine { required property var modelData; Layout.leftMargin: 0; k: pg.usbClass[modelData.cls] || modelData.id
                v: modelData.name + "  (" + modelData.id + (modelData.speed ? " · " + modelData.speed + " Mb/s" : "") + ")" }
        }
    }
    SHeader { text: qsTr("센서") }
    SText { visible: pg.sensN === 0; role: "sub"; text: qsTr("읽을 수 있는 온도·팬 센서가 없습니다.") }
    // rows follow the number of sensor chips (pg.sensN), not every reading: a reading only changes texts
    Repeater {
        model: pg.sensN
        SExpander {
            id: chipEx
            required property int index
            readonly property var chip: pg.sens[index] || ({ chip: "", items: [] })
            icon: "temperature-normal"; title: chip.chip
            subtitle: chip.items.length ? chip.items[0].label + " " + pg.sensorText(chip.items[0]) : ""
            Repeater {
                model: chipEx.chip.items.length
                InfoLine {
                    required property int index
                    readonly property var it: chipEx.chip.items[index]
                    k: it ? it.label : ""; v: it ? pg.sensorText(it) : ""
                }
            }
        }
    }
}
