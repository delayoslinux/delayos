import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// 시스템 › 전원 및 배터리 (power-profiles-daemon + powerdevilrc)
SPage {
    id: pg
    property var p: ({ profiles: [], battery: null })
    readonly property var profNames: ({ "power-saver": "절전", "balanced": "균형", "performance": "최고 성능" })
    readonly property var times: [60, 120, 300, 600, 900, 1800, 3600, 0]
    function tlabel(s) { return s === 0 ? "안 함" : s < 3600 ? (s / 60) + "분" : (s / 3600) + "시간" }
    function tidx(s) { var i = times.indexOf(s); return i < 0 ? 3 : i }
    function refresh() { win.call("sb.system.power", [], function(r) { if (r && !r.error) pg.p = r }); refreshMode() }

    Rectangle {
        visible: !!pg.p.battery
        Layout.fillWidth: true; Layout.preferredHeight: 84; Layout.bottomMargin: 8
        radius: Theme.rMd; color: Theme.card; border.width: 1; border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.035) : "#E6E7EB"
        RowLayout {
            anchors.fill: parent; anchors.margins: 18; spacing: 16
            SIcon { name: "battery-full"; size: 36; tint: Theme.text1 }
            ColumnLayout { spacing: 2
                SText { text: pg.p.battery ? pg.p.battery.percent + "%" : ""; font.pixelSize: 24; font.weight: Font.DemiBold }
                SText { role: "sub"; text: pg.p.battery ? ({ "Charging": "충전 중", "Discharging": "배터리 사용 중", "Full": "완전히 충전됨", "Not charging": "충전 안 함", "Unknown": "상태를 알 수 없음" }[pg.p.battery.status] || pg.p.battery.status) : "" } }
            Item { Layout.fillWidth: true }
        }
    }

    // ---- 성능 모드 (delay-perfmode): the same four modes as the Control Center chip, asked before switching
    property string mode: Theme.perfMode
    property string ask: ""
    function refreshMode() { win.call("sb.system.perfmode", [], function(r) { if (r && r.mode) { pg.mode = r.mode; Theme.perfMode = r.mode } }) }
    function askMode(m) { if (m !== pg.mode) { pg.ask = m; modeDialog.open() } }
    function applyMode(m) {
        pg.mode = m
        Theme.perfMode = m                 // opaque look and the chip at once; the script does the rest
        win.call("sb.system.set_perfmode", [m], function(r) { pg.refreshMode() })
    }

    SHeader { text: "성능" }
    SRow {
        key: "p-perfmode"; icon: "speedometer"; title: "성능 모드"
        subtitle: PerfModes.find(pg.mode).short + " · 제어 센터에서도 바꿀 수 있어요"
        Item {
            id: chips
            implicitWidth: 4 * 74
            implicitHeight: 32
            readonly property real segW: width / 4
            Rectangle { anchors.fill: parent; radius: height / 2; color: Theme.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05) }
            Rectangle {
                width: chips.segW; height: chips.height; radius: height / 2
                color: Theme.accent
                x: PerfModes.index(pg.mode) * chips.segW
                Behavior on x { NumberAnimation { duration: Theme.toggleMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeSpring } }
            }
            Repeater {
                model: PerfModes.modes
                delegate: Item {
                    id: seg
                    required property var modelData
                    required property int index
                    readonly property bool active: modelData.id === pg.mode
                    x: index * chips.segW; width: chips.segW; height: chips.height
                    scale: segMa.pressed ? 0.93 : 1
                    Behavior on scale { NumberAnimation { duration: Theme.pressMs; easing.type: Easing.OutCubic } }
                    Rectangle {
                        anchors.fill: parent; radius: height / 2; color: Theme.hover
                        opacity: segMa.containsMouse && !seg.active ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: Theme.fastMs } }
                    }
                    SText {
                        anchors.centerIn: parent
                        text: seg.modelData.name
                        font.pixelSize: 12; font.weight: Font.DemiBold
                        color: seg.active ? Theme.textOnAccent : Theme.text1
                    }
                    MouseArea { id: segMa; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, segMa); anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pg.askMode(seg.modelData.id) }
                }
            }
        }
    }
    SDialog {
        id: modeDialog
        parent: pg
        title: PerfModes.find(pg.ask).name + " 모드로 바꿀까요?"
        text: "바로 적용돼요. 언제든 되돌릴 수 있어요."
        acceptText: "전환"
        cardWidth: 420
        onAccepted: { close(); pg.applyMode(pg.ask) }
        Repeater {
            model: pg.ask !== "" ? PerfModes.lines(pg.ask) : []
            delegate: RowLayout {
                required property string modelData
                Layout.fillWidth: true
                spacing: 9
                Rectangle { Layout.alignment: Qt.AlignTop; Layout.topMargin: 6; width: 5; height: 5; radius: 2.5; color: Theme.accentText }
                SText { text: modelData; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true }
            }
        }
    }

    SHeader { text: "전원" }
    SRow {
        key: "p-profile"; icon: "speedometer"; title: "전원 모드"; subtitle: "게임할 때는 최고 성능, 배터리를 아끼려면 절전"
        enabled: pg.p.profiles.length > 0
        SDropdown {
            model: pg.p.profiles.map(function(x) { return pg.profNames[x] || x })
            currentIndex: Math.max(0, pg.p.profiles.indexOf(pg.p.profile))
            onActivated: (i) => win.call("sb.system.set_profile", [pg.p.profiles[i]])
        }
    }
    SRow {
        key: "p-sleep"; icon: "g:monitor"; title: "다음 시간 후 화면 끄기"
        SDropdown { model: pg.times.map(pg.tlabel); currentIndex: pg.p.screenOff === 0 ? 7 : pg.tidx(pg.p.screenOff || 600)
            onActivated: (i) => win.call("sb.system.set_timeout", ["screen", pg.times[i]]) }
    }
    SRow {
        icon: "g:moon"; title: "다음 시간 후 절전 모드로 전환"
        SDropdown { model: pg.times.map(pg.tlabel); currentIndex: pg.p.sleepAction === 0 ? 7 : pg.tidx(pg.p.sleep || 1800)
            onActivated: (i) => win.call("sb.system.set_timeout", ["sleep", pg.times[i]]) }
    }
    SRow { icon: "g:power"; title: "추가 전원 설정"; subtitle: "전원 단추, 덮개 닫기, 배터리 충전 한도"; chevron: true; onClicked: sys.detach(["kcmshell6", "kcm_powerdevilprofilesconfig"]) }
}
