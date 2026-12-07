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
        // 주의(성능): 이걸 바꾸면 느려져요 — 시간대 목록은 바뀌지 않으니 처음 한 번만 불러와요.
        if (!zones.length) win.call("sb.timelang.timezones", [], function(r) { if (Array.isArray(r)) pg.zones = r })
    }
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
    SRow { icon: "view-calendar"; title: qsTr("날짜 및 시간 직접 설정"); chevron: true; onClicked: sys.detach(["kcmshell6", "kcm_clock"]) }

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
    SRow { icon: "g:lang"; title: qsTr("지역 형식"); subtitle: qsTr("날짜, 시간, 숫자 및 통화 표시 형식"); chevron: true; onClicked: sys.detach(["kcmshell6", "kcm_regionandlang"]) }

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
