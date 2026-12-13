// 하는 일: 접근성 페이지예요 (Windows의 Win+U). 텍스트 크기, 마우스 포인터 크기, 애니메이션, 돋보기, 색 반전, 색 필터,
// 화면 읽기 프로그램, 시각적 경고음, 고정 키·필터 키·토글 키를 한곳에서 정해요.
// 부르는 곳: 시스템 페이지의 "접근성" 줄, Win+U (kglobalaccel org.delayos.accessibility.desktop → delay-settings accessibility).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

SPage {
    id: pg
    property var st: ({ zoom: true, motion: true, cursor: 24, filterMode: 0 })
    readonly property var cursorSizes: [24, 32, 48, 64, 96]
    function load() { win.call("sb.access.state", [], function(r) { if (r && !r.error) pg.st = r }) }
    function refresh() { load() }
    function apply(ctl, fn, args, after) {
        win.call(fn, args, function(r) {
            if (after) after()
            if (r && !r.error && r.ok === true) { pg.load(); return }
            win.call("sb.access.state", [], function(q) { if (q && !q.error) pg.st = q; ctl.sync() })
            win.toast(qsTr("설정을 바꾸지 못했습니다"), "g:cross")
        })
    }
    Component.onCompleted: load()

    SHeader { text: qsTr("시각"); Layout.topMargin: 0 }
    SRow {
        key: "ac-text"; icon: "g:font"; title: qsTr("텍스트 크기")
        subtitle: qsTr("디스플레이 배율로 텍스트와 앱의 크기를 바꿉니다")
        chevron: true; onClicked: pg.navigate("display#d-scale")
    }
    SRow {
        key: "ac-cursor"; icon: "g:cursor"; title: qsTr("마우스 포인터 크기")
        subtitle: qsTr("일부 앱은 다시 로그인한 뒤에 바뀝니다")
        SDropdown {
            id: curDd
            readonly property var vals: pg.cursorSizes.indexOf(pg.st.cursor) < 0 ? pg.cursorSizes.concat([pg.st.cursor]).sort(function(a, b) { return a - b }) : pg.cursorSizes
            model: vals.map(function(v) {
                var n = ({ 24: qsTr("보통"), 32: qsTr("크게"), 48: qsTr("더 크게"), 64: qsTr("아주 크게"), 96: qsTr("가장 크게") })[v]
                return n ? n + " (" + v + ")" : String(v)
            })
            currentIndex: Math.max(0, vals.indexOf(pg.st.cursor))
            onActivated: (i) => pg.apply(curDd, "sb.access.set_cursor_size", [vals[i]])
        }
    }
    SRow {
        key: "ac-motion"; icon: "preferences-desktop-effects"; title: qsTr("애니메이션 효과")
        subtitle: qsTr("끄면 창과 메뉴가 움직임 없이 바로 나타납니다")
        SToggle {
            id: motionTg
            checked: pg.st.motion !== false
            // the same setting as 개인 설정 › 애니메이션 효과 (끔 / 켬)
            onToggled: (on) => pg.apply(motionTg, "sb.appearance.set_motion", [on ? "on" : "off"], function() { win.readMotion() })
        }
    }
    SRow {
        key: "ac-zoom"; icon: "zoom-in"; title: qsTr("돋보기")
        subtitle: qsTr("Win + = 키로 확대, Win + - 키로 축소, Win + Esc 키로 끝냅니다")
        SToggle {
            id: zoomTg
            checked: pg.st.zoom !== false
            onToggled: (on) => pg.apply(zoomTg, "sb.access.set_effect", ["zoom", on])
        }
    }
    SRow {
        key: "ac-invert"; icon: "g:contrast"; title: qsTr("색 반전")
        subtitle: qsTr("화면의 색을 반대로 바꿉니다. Win + Ctrl + I 키로 잠깐 켜고 끌 수도 있습니다")
        SToggle {
            id: invTg
            checked: !!pg.st.invert
            onToggled: (on) => pg.apply(invTg, "sb.access.set_effect", ["invert", on])
        }
    }
    SRow {
        key: "ac-filter"; icon: "g:sun"; title: qsTr("색 필터")
        subtitle: qsTr("색을 구별하기 쉽게 화면의 색을 조정합니다")
        SToggle {
            id: filterTg
            checked: !!pg.st.filter
            onToggled: (on) => pg.apply(filterTg, "sb.access.set_effect", ["colorblindnesscorrection", on])
        }
    }
    SRow {
        key: "ac-filtermode"; title: qsTr("필터 종류")
        enabled: !!pg.st.filter
        SDropdown {
            id: modeDd
            implicitWidth: 220
            // KWin colorblindnesscorrection Mode: 0 protanopia, 1 deuteranopia, 2 tritanopia
            readonly property var vals: [1, 0, 2]
            model: [qsTr("적록(녹색 약함, 녹색약)"), qsTr("적록(적색 약함, 적색약)"), qsTr("청황(청색약)")]
            currentIndex: Math.max(0, vals.indexOf(pg.st.filterMode || 0))
            onActivated: (i) => pg.apply(modeDd, "sb.access.set_filter_mode", [vals[i]])
        }
    }
    SRow {
        key: "ac-reader"; icon: "audio-volume-high"; title: qsTr("화면 읽기 프로그램")
        subtitle: pg.st.orca ? qsTr("Orca가 화면의 내용을 소리 내어 읽어 줍니다")
                             : qsTr("DelayOS에는 화면 읽기 프로그램이 들어 있지 않습니다")
        SButton { visible: !!pg.st.orca; text: qsTr("시작"); onClicked: sys.detach(["orca"]) }
    }

    SHeader { text: qsTr("청각") }
    SRow {
        key: "ac-bell"; icon: "preferences-desktop-notification-bell"; title: qsTr("시각적 경고음")
        subtitle: qsTr("경고음이 울릴 때 화면을 깜박입니다")
        SToggle { id: bellTg; checked: !!pg.st.bell; onToggled: (on) => pg.apply(bellTg, "sb.access.set_key", ["bell", on]) }
    }

    SHeader { text: qsTr("키보드") }
    SRow {
        key: "ac-sticky"; icon: "input-keyboard"; title: qsTr("고정 키")
        subtitle: qsTr("Shift, Ctrl, Alt, Win 키를 한 번에 하나씩 눌러 바로 가기 키를 씁니다")
        SToggle { id: stickyTg; checked: !!pg.st.sticky; onToggled: (on) => pg.apply(stickyTg, "sb.access.set_key", ["sticky", on]) }
    }
    SRow {
        key: "ac-gestures"; icon: "input-keyboard"; title: qsTr("바로 가기 키로 켜기")
        subtitle: qsTr("Shift 키를 다섯 번 누르면 고정 키, 8초 동안 누르고 있으면 필터 키가 켜집니다")
        SToggle { id: gestTg; checked: !!pg.st.gestures; onToggled: (on) => pg.apply(gestTg, "sb.access.set_key", ["gestures", on]) }
    }
    SRow {
        key: "ac-slow"; icon: "input-keyboard"; title: qsTr("필터 키: 짧게 누른 키 무시")
        subtitle: qsTr("키를 잠깐 눌러서는 입력되지 않고 조금 누르고 있어야 입력됩니다")
        SToggle { id: slowTg; checked: !!pg.st.slow; onToggled: (on) => pg.apply(slowTg, "sb.access.set_key", ["slow", on]) }
    }
    SRow {
        key: "ac-bounce"; icon: "input-keyboard"; title: qsTr("필터 키: 반복 입력 무시")
        subtitle: qsTr("같은 키를 빠르게 여러 번 누르면 한 번만 입력됩니다")
        SToggle { id: bounceTg; checked: !!pg.st.bounce; onToggled: (on) => pg.apply(bounceTg, "sb.access.set_key", ["bounce", on]) }
    }
    SRow {
        key: "ac-toggle"; icon: "input-keyboard"; title: qsTr("토글 키")
        subtitle: qsTr("Caps Lock, Num Lock, Scroll Lock 키를 누르면 소리를 냅니다")
        SToggle { id: togTg; checked: !!pg.st.toggle; onToggled: (on) => pg.apply(togTg, "sb.access.set_key", ["toggle", on]) }
    }
}
