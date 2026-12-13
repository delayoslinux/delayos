// 하는 일: 설정 › 개인 설정 › 글꼴 페이지예요. 일반·고정 폭·작은 글씨·도구 모음·메뉴·창 제목 글꼴과 크기, 부드럽게 그리기,
// 서브픽셀, 힌팅, 글꼴 DPI를 정해요. (12-10: KDE의 kcm_fonts 창 대신)
// 부르는 곳: 개인 설정 페이지의 "글꼴" (registry.js의 fonts).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

SPage {
    id: pg
    property var f: ({})
    property var fam: ({ all: [], mono: [] })
    readonly property var sizes: [6, 7, 8, 9, 10, 11, 12, 13, 14, 16, 18, 20, 22, 24]
    readonly property var dpis: [0, 96, 120, 144, 168, 192]

    function load() { win.call("sb.looks.fonts", [], function(r) { if (r && !r.error) pg.f = r }) }
    function refresh() {
        load()
        // the family list is made once by the backend (fc-list is slow) and kept here
        if (!fam.all.length) win.call("sb.looks.families", [], function(r) { if (r && !r.error && r.all) pg.fam = r })
    }
    function apply(ctl, fn, args) {
        win.call(fn, args, function(r) {
            if (r && !r.error && r.ok === true) { pg.load(); return }
            win.call("sb.looks.fonts", [], function(q) { if (q && !q.error) pg.f = q; ctl.sync() })
            win.toast(qsTr("글꼴 설정을 바꾸지 못했습니다"), "g:cross")
        })
    }
    function famOf(role) { return pg.f[role] ? pg.f[role].family : "" }
    function sizeOf(role) { return pg.f[role] ? pg.f[role].size : 10 }
    // the saved family is always in the list, even before fc-list answered or when it is not installed
    function famList(role) {
        var base = role === "fixed" ? pg.fam.mono : pg.fam.all
        var c = famOf(role)
        return (c && base.indexOf(c) < 0) ? [c].concat(base) : base
    }
    function sizeList(role) {
        var c = sizeOf(role), l = sizes.slice()
        if (l.indexOf(c) < 0) { l.push(c); l.sort(function(x, y) { return x - y }) }
        return l
    }
    Component.onCompleted: refresh()

    SHeader { text: qsTr("글꼴") }
    Repeater {
        model: [
            { role: "font", title: qsTr("일반"), sub: qsTr("창과 앱 대부분의 글자"), icon: "g:font" },
            { role: "fixed", title: qsTr("고정 폭"), sub: qsTr("터미널과 코드 편집기"), icon: "g:terminal" },
            { role: "smallestReadableFont", title: qsTr("작은 글꼴"), sub: qsTr("작은 설명 글자"), icon: "g:font" },
            { role: "toolBarFont", title: qsTr("도구 모음"), sub: qsTr("도구 모음 단추의 글자"), icon: "g:font" },
            { role: "menuFont", title: qsTr("메뉴"), sub: qsTr("메뉴 항목의 글자"), icon: "g:font" },
            { role: "activeFont", title: qsTr("창 제목"), sub: qsTr("창 제목 표시줄의 글자"), icon: "g:font" }
        ]
        delegate: SRow {
            id: frow
            required property var modelData
            readonly property string role: modelData.role
            readonly property var fams: pg.famList(role)
            readonly property var szs: pg.sizeList(role)
            Layout.fillWidth: true
            key: "f-" + role
            icon: modelData.icon; title: modelData.title; subtitle: modelData.sub
            Row {
                spacing: 8
                SDropdown {
                    id: famDd; implicitWidth: 200
                    model: frow.fams
                    currentIndex: Math.max(0, frow.fams.indexOf(pg.famOf(frow.role)))
                    onActivated: (i) => pg.apply(famDd, "sb.looks.set_font", [frow.role, frow.fams[i], pg.sizeOf(frow.role)])
                }
                SDropdown {
                    id: sizeDd; implicitWidth: 76
                    model: frow.szs.map(function(s) { return String(s) })
                    currentIndex: Math.max(0, frow.szs.indexOf(pg.sizeOf(frow.role)))
                    onActivated: (i) => pg.apply(sizeDd, "sb.looks.set_font", [frow.role, pg.famOf(frow.role), frow.szs[i]])
                }
            }
        }
    }

    SHeader { text: qsTr("글꼴 표시") }
    SRow {
        key: "f-aa"; icon: "g:font"
        title: qsTr("글꼴 부드럽게 표시"); subtitle: qsTr("글자 가장자리를 매끄럽게 그립니다")
        SToggle { id: aaTg; checked: pg.f.antialias !== false; onToggled: (on) => pg.apply(aaTg, "sb.looks.set_render", ["antialias", on]) }
    }
    SRow {
        key: "f-subpixel"; icon: "g:monitor"; enabled: pg.f.antialias !== false
        title: qsTr("서브픽셀 렌더링"); subtitle: qsTr("LCD 화면에서 글자를 더 선명하게 그립니다")
        SDropdown { id: spDd; readonly property var vals: ["none", "rgb", "bgr"]
            model: [qsTr("사용 안 함"), "RGB", "BGR"]
            currentIndex: Math.max(0, vals.indexOf(pg.f.subpixel || "none"))
            onActivated: (i) => pg.apply(spDd, "sb.looks.set_render", ["subpixel", vals[i]]) }
    }
    SRow {
        key: "f-hinting"; icon: "g:font"; enabled: pg.f.antialias !== false
        title: qsTr("힌팅"); subtitle: qsTr("글자를 화면 픽셀에 맞추는 정도")
        SDropdown { id: hsDd; readonly property var vals: ["none", "slight", "medium", "full"]
            model: [qsTr("없음"), qsTr("약하게"), qsTr("보통"), qsTr("강하게")]
            currentIndex: Math.max(0, vals.indexOf(pg.f.hinting || "slight"))
            onActivated: (i) => pg.apply(hsDd, "sb.looks.set_render", ["hinting", vals[i]]) }
    }
    SRow {
        key: "f-dpi"; icon: "g:monitor"
        title: qsTr("글꼴 DPI 고정"); subtitle: qsTr("다시 로그인하면 적용됩니다. 화면 전체 크기는 디스플레이의 배율에서 바꾸세요")
        SDropdown { id: dpiDd
            readonly property var vals: (pg.f.dpi && pg.dpis.indexOf(pg.f.dpi) < 0) ? pg.dpis.concat([pg.f.dpi]) : pg.dpis
            model: vals.map(function(v) { return v === 0 ? qsTr("끔") : v + " DPI" })
            currentIndex: Math.max(0, vals.indexOf(pg.f.dpi || 0))
            onActivated: (i) => pg.apply(dpiDd, "sb.looks.set_dpi", [vals[i]]) }
    }
}
