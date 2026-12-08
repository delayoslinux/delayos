// 하는 일: 시간 및 언어 페이지예요. 표준 시간대, 자동 시간 맞춤, 표시 언어, 자판 배열을 바꿔요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 file: "Time"을 보고 pages/Time.qml을 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// 시간 및 언어 (timedatectl / localectl / plasma-localerc / kxkbrc). English is the default; the language list is /usr/share/delayos/languages.conf (delay-setlang).
SPage {
    id: pg
    property var st: ({ timezone: "UTC", ntp: true, now: "", lang: "en_US.UTF-8", langs: [], layouts: ["us"], layoutChoices: [] })
    property var zones: []
    function load() { win.call("sb.timelang.state", [], function(r) { if (r && !r.error) pg.st = r }) }
    function refresh() {
        load()
        loadFormats()
        // 주의(성능): 이걸 바꾸면 느려져요 — 시간대 목록은 바뀌지 않으니 처음 한 번만 불러와요.
        if (!zones.length) win.call("sb.timelang.timezones", [], function(r) { if (Array.isArray(r)) pg.zones = r })
    }
    // 날짜 및 시간 직접 설정
    property bool timeBusy: false
    function setTime() {
        if (timeBusy) return
        timeBusy = true
        win.call("sb.timelang.set_time", [dateField.text.trim(), timeField.text.trim()], function(r) {
            pg.timeBusy = false
            if (r && r.ok) win.toast(qsTr("날짜와 시간을 바꿨습니다"))
            else if (r && r.msg === "format") win.toast(qsTr("날짜나 시간 형식이 맞지 않습니다"), "g:cross")
            else win.toast(qsTr("날짜와 시간을 바꾸지 못했습니다"), "g:cross")
            pg.load()
        })
    }
    // 지역 형식 (plasma-localerc [Formats])
    property var fmt: ({ cur: "", list: [] })
    function loadFormats() { win.call("sb.timelang.formats", [], function(r) { if (r && r.list) pg.fmt = r }) }
    function fmtIdx() { for (var i = 0; i < fmt.list.length; i++) if (fmt.list[i].id === fmt.cur) return i; return 0 }
    readonly property string fmtSample: fmt.list.length ? (fmt.list[fmtIdx()].sample || "") : ""
    function langIdx() { for (var i = 0; i < st.langs.length; i++) if (st.langs[i].id === st.lang) return i; return 0 }
    function hasLayout(id) { return st.layouts.indexOf(id) >= 0 }

    Rectangle {
        Layout.fillWidth: true; Layout.preferredHeight: 80; Layout.bottomMargin: 8; radius: Theme.rMd; color: Theme.card; border.width: 1; border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.035) : "#E9E9EC"
        RowLayout { anchors.fill: parent; anchors.margins: 18; spacing: 16
            Image { Layout.preferredWidth: 36; Layout.preferredHeight: 36; sourceSize: Qt.size(72, 72); source: win.navIcon("time") }
            ColumnLayout { id: clockInfo; spacing: 2; transform: Translate { id: clockShift }
                SText { text: pg.st.now; font.pixelSize: 20; font.weight: Font.DemiBold }
                SText { text: pg.st.timezone; role: "sub"; font.pixelSize: 12 } } }
        // another zone: the new time fades up in place
        SSwapIn { target: clockInfo; shift: clockShift; value: pg.st.timezone }
    }

    SHeader { text: qsTr("날짜 및 시간"); Layout.topMargin: 4 }
    SRow {
        icon: "chronometer"; title: qsTr("자동으로 시간 설정"); subtitle: qsTr("인터넷 시간 서버와 동기화")
        SToggle { checked: pg.st.ntp; onToggled: (on) => { pg.st = Object.assign({}, pg.st, { ntp: on }); win.call("sb.timelang.set_ntp", [on], pg.load) } }
    }
    SRow {
        key: "tz"; icon: "globe"; title: qsTr("표준 시간대")
        SDropdown {
            id: tzDd
            implicitWidth: 240
            model: pg.zones
            currentIndex: pg.zones.indexOf(pg.st.timezone)
            displayText: pg.st.timezone
            // the clock card follows the answer (the backend gives the time in the new zone)
            onActivated: (i) => win.call("sb.timelang.set_timezone", [pg.zones[i]], function(r) {
                if (!r || r.error || r.ok !== true) { tzDd.sync(); win.toast(qsTr("표준 시간대를 바꾸지 못했습니다"), "g:cross") }
                pg.load()
            })
        }
    }
    // 날짜 및 시간 직접 설정 (KDE's date and time window had this): only while the automatic time is off
    SRow {
        key: "t-manual"; icon: "view-calendar"; title: qsTr("날짜 및 시간 직접 설정")
        subtitle: pg.st.ntp ? qsTr("자동으로 시간 설정을 끄면 바꿀 수 있습니다") : qsTr("날짜는 2026-12-31, 시간은 24시간제 14:30처럼 입력")
        enabled: !pg.st.ntp
        Row { spacing: 8
            SField { id: dateField; anchors.verticalCenter: parent.verticalCenter; width: 118; implicitHeight: 34; search: false; placeholder: "YYYY-MM-DD"; text: pg.st.date || "" }
            SField { id: timeField; anchors.verticalCenter: parent.verticalCenter; width: 74; implicitHeight: 34; search: false; placeholder: "HH:MM"; text: pg.st.time || ""; onAccepted: pg.setTime() }
            SButton { anchors.verticalCenter: parent.verticalCenter; text: qsTr("변경"); kind: "accent"; busy: pg.timeBusy; onClicked: pg.setTime() }
        }
    }

    SHeader { text: qsTr("언어 및 지역") }
    SRow {
        key: "lang"; icon: "g:lang"; title: qsTr("표시 언어"); subtitle: qsTr("설정, 파일 탐색기 같은 DelayOS 기능에 사용하는 언어. 다시 로그인하면 적용됩니다.")
        SDropdown {
            implicitWidth: 200
            model: pg.st.langs.map(function(l) { return l.label })
            currentIndex: pg.langIdx()
            onActivated: (i) => win.call("sb.timelang.set_lang", [pg.st.langs[i].id], function(r) { pg.load(); if (r && r.ok) win.toast(qsTr("다시 로그인하면 적용됩니다")); else win.toast(qsTr("언어를 바꾸지 못했습니다"), "g:cross") })
        }
    }
    // 지역 형식 (KDE's region window had this): one locale for dates, numbers and money; the generated locales only
    SRow {
        key: "t-formats"; icon: "g:lang"; title: qsTr("지역 형식")
        subtitle: pg.fmtSample !== "" ? qsTr("예: %1").arg(pg.fmtSample) : qsTr("날짜, 시간, 숫자 및 통화 표시 형식")
        SDropdown { id: fmtDd; implicitWidth: 240; model: pg.fmt.list.map(function(f) { return f.label }); currentIndex: pg.fmtIdx()
            onActivated: (i) => win.call("sb.timelang.set_formats", [pg.fmt.list[i].id], function(r) {
                if (r && r.ok) win.toast(qsTr("다시 로그인하면 적용됩니다")); else { fmtDd.sync(); win.toast(qsTr("지역 형식을 바꾸지 못했습니다"), "g:cross") }
                pg.loadFormats()
            }) }
    }
    SRow { icon: "configure"; title: qsTr("다른 지역 형식"); subtitle: qsTr("목록에 없는 지역, 숫자나 통화만 따로 바꾸기"); chevron: true; onClicked: sys.detach(["kcmshell6", "kcm_regionandlang"]) }

    SHeader { text: qsTr("키보드"); property string key: "kbd"; function highlight() {} }
    SListIn { repeater: layoutRep }
    Repeater {
        id: layoutRep
        model: pg.st.layoutChoices
        SRow {
            icon: "input-keyboard"; title: modelData.label
            subtitle: modelData.id === "kr" ? qsTr("한/영 키나 Win+Space로 한글과 영어를 전환합니다") : ""
            SToggle {
                id: lt
                checked: pg.hasLayout(modelData.id)
                onToggled: (on) => {
                    var l = pg.st.layouts.slice()
                    if (on && l.indexOf(modelData.id) < 0) l.push(modelData.id)
                    if (!on) l = l.filter(function(x) { return x !== modelData.id })
                    // the last layout cannot be turned off: the switch goes back on
                    if (l.length === 0) { lt.sync(); win.toast(qsTr("자판 배열이 하나는 있어야 합니다"), "g:cross"); return }
                    pg.st = Object.assign({}, pg.st, { layouts: l })
                    win.call("sb.timelang.set_layouts", [l], pg.load)
                }
            }
        }
    }
    SRow {
        visible: !!pg.st.ime; icon: "input-keyboard-virtual"; title: qsTr("한국어 입력기 (") + pg.st.ime + ")"; subtitle: qsTr("한글 입력 방식과 단축키")
        chevron: true; onClicked: sys.detach(pg.st.ime === "kime" ? ["kime-indicator"] : ["fcitx5-configtool"])
    }
    SRow { icon: "input-keyboard"; title: qsTr("키보드 단축키"); subtitle: qsTr("Windows와 같은 단축키 · Win+S 검색, Win+V 클립보드, Win+Shift+S 캡처"); chevron: true; onClicked: pg.navigate("shortcuts") }
}
