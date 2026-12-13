// 하는 일: 지역 형식 페이지예요. 기본 지역과 숫자, 시간, 통화, 측정 단위, 용지 크기 형식을 항목별로 따로 고르고
//   고른 형식의 보기를 보여 줘요. (12-10: KDE의 kcm_regionandlang 창 대신)
// 부르는 곳: 시간 및 언어 페이지의 "다른 지역 형식" (registry.js의 regionfmt).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

SPage {
    id: pg
    property var st: ({ list: [], lang: "", cats: {}, samples: {} })
    readonly property var labels: st.list.map(function(l) { return l.label })
    function load() { win.call("sb.regionfmt.state", [], function(r) { if (r && !r.error && r.list) pg.st = r }) }
    function refresh() { load() }        // (SPage calls it when the page is built and shown)
    function idx(id) { for (var i = 0; i < st.list.length; i++) if (st.list[i].id === id) return i; return -1 }
    function langLabel() { var i = idx(st.lang); return i >= 0 ? st.list[i].label : st.lang }
    // saved: re-login toast; refused: the dropdown goes back
    function apply(dd, fn, args) {
        win.call(fn, args, function(r) {
            if (r && !r.error && r.ok === true) win.toast(qsTr("다시 로그인하면 적용됩니다"))
            else { dd.sync(); win.toast(qsTr("지역 형식을 바꾸지 못했습니다"), "g:cross") }
            pg.load()
        })
    }

    SRow { icon: "dialog-information"; title: qsTr("바꾼 형식은 다시 로그인하면 적용됩니다"); subtitle: qsTr("이 PC에 준비된 지역만 고를 수 있습니다") }

    SHeader { text: qsTr("지역") }
    SRow {
        key: "rf-region"; icon: "globe"; title: qsTr("기본 지역")
        subtitle: qsTr("따로 고르지 않은 형식은 이 지역을 따릅니다")
        SDropdown { id: langDd; implicitWidth: 240; model: pg.labels; currentIndex: Math.max(0, pg.idx(pg.st.lang))
            onActivated: (i) => pg.apply(langDd, "sb.regionfmt.set_lang", [pg.st.list[i].id]) }
    }

    SHeader { text: qsTr("형식") }
    Repeater {
        model: [
            { cat: "LC_NUMERIC", title: qsTr("숫자"), icon: "accessories-calculator", key: "rf-number" },
            { cat: "LC_TIME", title: qsTr("시간"), icon: "chronometer", key: "rf-time" },
            { cat: "LC_MONETARY", title: qsTr("통화"), icon: "wallet-open", key: "rf-money" },
            { cat: "LC_MEASUREMENT", title: qsTr("측정 단위"), icon: "measure", key: "rf-measure" },
            { cat: "LC_PAPER", title: qsTr("용지 크기"), icon: "document-print", key: "rf-paper" }
        ]
        delegate: SRow {
            required property var modelData
            readonly property string saved: (pg.st.cats && pg.st.cats[modelData.cat]) || ""
            readonly property string sample: (pg.st.samples && pg.st.samples[modelData.cat]) || ""
            key: modelData.key; icon: modelData.icon; title: modelData.title
            subtitle: sample !== "" ? qsTr("예: %1").arg(sample) : ""
            SDropdown {
                id: dd
                implicitWidth: 240
                model: [qsTr("지역과 같게 (%1)").arg(pg.langLabel())].concat(pg.labels)
                currentIndex: saved === "" ? 0 : Math.max(0, pg.idx(saved) + 1)
                onActivated: (i) => pg.apply(dd, "sb.regionfmt.set_cat", [modelData.cat, i === 0 ? "" : pg.st.list[i - 1].id])
            }
        }
    }
}
