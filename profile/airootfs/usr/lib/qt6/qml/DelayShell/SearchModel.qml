import QtQuick
import org.kde.milou as Milou
import "ResultLogic.js" as Logic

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
    Timer { id: queryTimer; interval: 12; onTriggered: sm.applyQuery() }
    function applyQuery() {
        queryTimer.stop()
        const q = sm.query.trim().length > 0 ? sm.query : ""
        if (q !== "") SearchCore.owner = sm
        if (SearchCore.owner === sm) SearchCore.queryString = q
        rebuild()
    }
    Component.onDestruction: if (SearchCore.owner === sm) { SearchCore.queryString = ""; SearchCore.owner = null }
    Timer { id: rebuildTimer; interval: 15; onTriggered: sm.rebuild() }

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
            r.push({ src: -1, kind: "web", title: "“" + q + "” 웹에서 검색", subtitle: "웹 검색",
                     icon: "", glyph: "globe" })
        // nothing visible changed (a runner that finished late with nothing we show, e.g. the web search
        // fallback): keep the old array, or the list would rebuild every row and draw another frame
        if (r.length === rows.length && r.every((x, k) => x.src === rows[k].src && x.title === rows[k].title
                                                 && x.subtitle === rows[k].subtitle && x.kind === rows[k].kind))
            return
        rows = r
    }

    // Enter / click: answers are copied, the web row opens the browser, the rest run through KRunner
    function activate(i) {
        if (queryTimer.running)
            applyQuery()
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
