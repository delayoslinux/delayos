// 하는 일: KRunner 결과를 DelayOS 결과 줄 모양(rows)으로 바꿔요. 계산 답이 있으면 답만, 아니면 결과 + "웹에서 검색".
// 부르는 곳: plasmoids/org.delayos.start/contents/ui/StartPanel.qml, plasmoids/org.delayos.commandbar/contents/ui/CommandBar.qml.
import QtQuick
import org.kde.milou as Milou
import "ResultLogic.js" as Logic
import DelayUI

// KRunner (Milou) results reshaped for the DelayOS rows (§4.3 / §5):
//  - when the query gives an instant answer (calculator, units, currency) only the answers are shown
//  - otherwise up to maxRows results, then "웹에서 검색" as the last row
// rows: [{ src: model row or -1 (web), kind, title, subtitle, icon, glyph }]
Item {
    id: sm
    property string query: ""
    property int maxRows: 7
    property bool webRow: true
    property var rows: []
    signal done()

    visible: false

    // the KRunner model is shared (SearchCore): this one listens to it while its own query is the current one
    readonly property bool mine: SearchCore.owner === sm
    Connections {
        target: SearchCore
        enabled: sm.mine
        function onRowsInserted() { rebuildTimer.restart() }
        function onRowsRemoved() { rebuildTimer.restart() }
        function onModelReset() { rebuildTimer.restart() }
        function onDataChanged() { rebuildTimer.restart() }
    }
    // The key that changed the query is drawn first; KRunner gets the new text a moment later. Handing
    // it the text starts the runners' match round on this (the GUI) thread, and doing that inside the key
    // handler held the frame with the typed character back by that long. Keys typed faster than the delay
    // are given to KRunner as one query.
    // (an emptied query is applied at once: a popup that opens with a cleared field never shows old rows)
    onQueryChanged: if (sm.query.trim().length === 0) applyQuery(); else queryTimer.restart()
    // 주의(성능): 이걸 바꾸면 느려져요 — 키 처리 안에서 KRunner 에 바로 넘기면, 친 글자가 그려지는 프레임이 그만큼 늦어져요
    Timer { id: queryTimer; interval: 12; onTriggered: sm.applyQuery() }
    function applyQuery() {
        queryTimer.stop()
        const q = sm.query.trim().length > 0 ? sm.query : ""
        if (q !== "") SearchCore.owner = sm
        _pending = -1; pendTimer.stop()
        if (SearchCore.owner === sm && SearchCore.queryString !== q) { SearchCore.queryString = q; _fresh = q === "" || SearchCore.querying !== true }
        if (q === "") _fresh = true
        rebuild()
    }
    Component.onDestruction: if (SearchCore.owner === sm) { SearchCore.queryString = ""; SearchCore.owner = null }
    Timer { id: rebuildTimer; interval: 15; onTriggered: sm.rebuild() }
    // Enter right after the last key ("calc" + Enter in one burst): the runners answer a query some ms after
    // KRunner gets it, and not all at once. Until then `rows` are the rows of the text before, or the first
    // runner's part of the answer: Enter ran whatever was on top at that moment (seen: KCalc for "calc",
    // where the finished list has 계산기 first). An activation that comes before the runners have finished
    // the current query waits for that (as Milou's own view does), 300 ms at most; a changed or emptied
    // query drops it.
    property bool _fresh: true
    property int _pending: -1
    Connections {
        target: SearchCore
        enabled: sm.mine
        function onQueryingChanged() {
            if (SearchCore.querying) { if (sm.query.trim().length > 0) sm._fresh = false }
            else if (!sm._fresh) sm._settle()
        }
    }
    Timer { id: pendTimer; interval: 300; onTriggered: sm._settle() }
    function _settle() {
        _fresh = true
        rebuildTimer.stop()
        rebuild()
        const i = _pending
        _pending = -1
        pendTimer.stop()
        if (i >= 0 && rows.length > 0) activate(Math.min(i, rows.length - 1))
    }

    TextEdit { id: clip; visible: false }

    function role(i, r) { return SearchCore.data(SearchCore.index(i, 0), r) }

    function rebuild() {
        const q = query.trim()
        if (q.length === 0 || !mine) { rows = []; return }
        const n = SearchCore.rowCount()
        let answers = [], others = [], own = []
        const webKw = Logic.explicitWebShortcut(q)
        for (let i = 0; i < n; i++) {
            const id = role(i, Milou.ResultsModel.IdRole)
            const kind = Logic.kindOf(id, role(i, Milou.ResultsModel.CategoryRole))
            const display = String(role(i, Qt.DisplayRole) || "")
            const subtext = String(role(i, Milou.ResultsModel.SubtextRole) || "")
            if (Logic.isAnswer(kind)) {
                answers.push({ src: i, kind: kind, title: Logic.prettyAnswer(display),
                               subtitle: Logic.answerSubtitle(kind, q, subtext),
                               icon: "", glyph: Logic.glyphFor(kind) })
            } else if (kind !== "web" || webKw) {
                (Logic.isDelayApp(id) ? own : others).push({ src: i, kind: kind, title: display, subtitle: subtext,
                              icon: role(i, Qt.DecorationRole), glyph: "" })
            }
        }
        others = own.concat(others)
        let r = answers.length > 0 ? answers.slice(0, maxRows) : others.slice(0, maxRows)
        if (answers.length === 0 && webRow)
            r.push({ src: -1, kind: "web", title: Tr.t("“%1” 웹에서 검색").replace("%1", () => q), subtitle: Tr.t("웹 검색"),
                     icon: "", glyph: "globe" })
        // nothing visible changed (a runner that finished late with nothing we show, e.g. the web search
        // fallback): keep the old array, or the list would rebuild every row and draw another frame
        // 주의(성능): 이걸 바꾸면 느려져요 — 보이는 게 안 바뀌었으면 옛 배열을 그대로 둬요. 새 배열을 넣으면 모든 줄을 다시 그려요
        if (r.length === rows.length && r.every((x, k) => x.src === rows[k].src && x.title === rows[k].title
                                                 && x.subtitle === rows[k].subtitle && x.kind === rows[k].kind))
            return
        rows = r
    }

    // Enter / click: answers are copied, the web row opens the browser, the rest run through KRunner
    function activate(i) {
        if (queryTimer.running)
            applyQuery()
        if (!_fresh && query.trim().length > 0) { _pending = i; pendTimer.restart(); return true }
        const row = rows[i]
        if (!row) return false
        if (Logic.isAnswer(row.kind)) {
            clip.text = row.title
            clip.selectAll()
            clip.copy()
            clip.text = ""
        } else if (row.src < 0) {
            Qt.openUrlExternally(Logic.webSearchUrl(query.trim()))
        } else {
            SearchCore.run(SearchCore.index(row.src, 0))
        }
        done()
        return true
    }
}
