// 하는 일: 큰 파일용 편집 칸이에요. 화면에 보이는 줄만 그리고, 글은 파이썬(bigdoc.py)이 들고 있어요.
// 부르는 곳: notepad/qml/Main.qml (큰 파일을 열 때만 Loader로 불러와요).
import QtQuick
import QtQuick.Templates as T
import DelayUI
import DelayNotepad

// One large document (files above Main.qml `largeFile`). Looks like Editor.qml, but the text lives in
// Python (bigdoc.py LargeDoc) and only the rows on screen exist as items.
//
// View: a fixed pool of one-row TextEdits (read-only; they give the same glyphs, line heights, wrapping
// and selection colours as the small editor, and positionAt()/positionToRectangle() for the caret and the
// mouse). Row r is shown by pool item r % pool, so scrolling by one row changes the text of one item.
// The scroll position is (topRow, topOff): the first row on screen and how many of its pixels are above
// the top edge. No coordinate ever grows with the document, so a file of any length scrolls exactly.
// Input: a LargeInput item has the focus; keys are handled in key(), the input method's composition
// (한글) is shown inside the cursor's row.
Item {
    id: root
    property var doc: null                 // LargeDoc
    property real zoom: 1.0
    property bool wrap: true
    readonly property bool large: true
    // kept per editor by Main.qml (see saveSession)
    property int rev: 0
    property int stashedRev: 0
    property double stashedAt: 0
    property string fromStash: ""          // the text is being read from this stash file (session restore)
    property int selLength: 0              // for the status bar; follows the selection a moment later
    property bool regexNote: false         // the find bar is in regular-expression mode
    // shown in the status bar: what differs from the small editor
    readonly property string note: qsTr("큰 파일 모드")
        + (doc && doc.softRows ? qsTr(" · 아주 긴 줄은 2,048자씩 나눠서 보여 줘요") : "")
        + (regexNote ? qsTr(" · 정규식 문법이 조금 다를 수 있어요") : "")
        + (doc && doc.busy ? qsTr(" · 처리하는 중이에요…") : "")
    signal edited()
    signal zoomBy(real d)
    signal zoomReset()
    signal opened(bool ok, string error)

    // the part of TextArea's interface that Main.qml uses
    readonly property QtObject area: QtObject {
        readonly property int cursorPosition: root.doc ? root.doc.tick : 0
        readonly property int length: root.doc ? root.doc.length : 0
        readonly property bool canUndo: root.doc ? root.doc.canUndo : false
        readonly property bool canRedo: root.doc ? root.doc.canRedo : false
        function undo() { root.act(() => root.doc.undo()) }
        function redo() { root.act(() => root.doc.redo()) }
        function cut() { root.act(() => root.doc.cut()) }
        function copy() { root.doc.copy() }
        function paste() { root.act(() => root.doc.paste()) }
        function selectAll() { root.doc.selectAll() }
    }

    function focusEditor() { input.forceActiveFocus() }
    function lineCol() {
        if (!doc) return { line: 1, col: 1 }
        const r = doc.lineCol()
        return { line: r[0], col: r[1] }
    }
    function openFile(path) { doc.load(path) }
    function insertText(s) { act(() => doc.insert(s)) }
    function goToLine(n) { input.commitPreedit(); doc.goToLine(n); goalX = -1; ensureCursorVisible(true) }
    // an edit or a cursor move from outside the key handler: finish the composition, do it, follow the cursor
    function act(fn) {
        if (!doc || doc.busy) return
        input.commitPreedit()
        fn()
        goalX = -1
        ensureCursorVisible(false)
    }
    // save in a thread; cb({ ok, error, clean }) when it is written
    property var _saves: ({})
    function saveTo(path, eol, encoding, cb) {
        input.commitPreedit()
        _saves[doc.save(path, eol, encoding)] = cb
    }

    Component.onCompleted: if (!doc) doc = backend.newDoc()
    Component.onDestruction: if (doc) backend.dropDoc(doc)

    // ---------- geometry ----------
    readonly property int fontPx: Math.round(14 * zoom)
    FontMetrics { id: fm; font.family: Theme.mono; font.pixelSize: root.fontPx }
    readonly property real lineH: Math.max(8, fm.height)
    // 주의(성능): 이걸 바꾸면 느려져요 — 화면에 보이는 줄 수만큼만 줄 칸을 만들어요(8개 단위로 올림).
    readonly property int pool: Math.ceil((Math.ceil(view.height / lineH) + 3) / 8) * 8
    property int topRow: 0
    property real topOff: -16              // 16 px of padding above the first row, as in Editor.qml
    property int lastRow: 0                // last row that has an item
    property real bottomY: 0               // y below that row
    property real hx: 0                    // horizontal scroll (no wrap)
    property real maxW: 0                  // widest row seen so far (no wrap)
    property real goalX: -1                // column kept while moving up and down
    property bool laying: false
    property int pass: 0

    // 줄 번호 r은 줄 칸 (r % 개수)에 그려요. 스크롤하면 같은 칸을 돌려 써요.
    function slot(r) { return rep.count > 0 ? rep.itemAt(r % rep.count) : null }
    function itemOf(r) { const d = slot(r); return d && d.live && d.row === r ? d : null }

    function fill(d, r) {
        let t = doc.rowText(r)
        if (input.preedit.length > 0 && r === doc.cursorRow) {
            const c = doc.cursorCol
            t = t.substring(0, c) + input.preedit + t.substring(c)
        }
        d.row = r
        if (d.text !== t) d.text = t
        d.live = true
        d.sa = d.sb = -1
        applySel(d)
        d.marks = doc.findActive ? doc.rowMatches(r) : none
        if (!wrap && d.implicitWidth > maxW) maxW = d.implicitWidth
    }
    readonly property var none: []
    function rowH(r) {
        const d = slot(r)
        if (!d) return lineH
        if (!(d.live && d.row === r)) fill(d, r)
        return d.height
    }
    function relayout() {
        if (!doc || laying || rep.count === 0) return
        laying = true
        const n = doc.rowCount, H = view.height
        if (topRow > n - 1) { topRow = n - 1; topOff = topRow === 0 ? -16 : 0 }
        pass += 1
        let y = -topOff, r = topRow, used = 0
        while (used < rep.count && r < n && y < H) {
            const d = rep.itemAt(r % rep.count)
            if (!(d.live && d.row === r)) fill(d, r)
            d.y = y
            d.pass = pass
            y += d.height
            ++r; ++used
        }
        lastRow = r - 1
        bottomY = y
        for (let k = 0; k < rep.count; ++k) {
            const d = rep.itemAt(k)
            if (d.live && d.pass !== pass) { d.live = false; d.row = -1 }
        }
        laying = false
        updateBars()
        updateCaret()
    }
    function invalidate(first, last) {
        for (let k = 0; k < rep.count; ++k) {
            const d = rep.itemAt(k)
            if (d && d.row >= first && d.row <= last) d.row = -1
        }
    }
    function normalize() {
        const n = doc.rowCount
        let guard = 0
        while (topRow < n - 1 && guard++ < 4000) {
            const h = rowH(topRow)
            if (topOff < h) break
            topOff -= h
            ++topRow
        }
        while (topOff < 0 && topRow > 0 && guard++ < 8000) { --topRow; topOff += rowH(topRow) }
        if (topRow === 0 && topOff < -16) topOff = -16
    }
    function clampEnd() {
        if (lastRow >= doc.rowCount - 1 && bottomY + 16 < view.height && (topRow > 0 || topOff > -16)) {
            topOff -= view.height - (bottomY + 16)
            normalize()
            relayout()
        }
    }
    function scrollBy(dy) {
        if (!doc || dy === 0) return
        topOff += dy
        normalize()
        relayout()
        clampEnd()
    }
    function scrollTo(row, off) {
        topRow = Math.max(0, Math.min(row, doc.rowCount - 1))
        topOff = topRow === 0 && off <= 0 ? -16 : off
        relayout()
        clampEnd()
    }
    function setHx(v) {
        hx = wrap ? 0 : Math.max(0, Math.min(v, maxW + 30 - view.width))
        updateBars()
        updateCaret()
    }
    function ensureCursorVisible(centre) {
        if (!doc || rep.count === 0) return
        const cr = doc.cursorRow
        if (cr < topRow) {
            if (centre || topRow - cr > 3) { scrollTo(cr, 0); scrollBy(-view.height / 3) }
            else scrollTo(cr, 0)
        } else if (cr > lastRow) {
            if (centre || cr - lastRow > 3) { scrollTo(cr, 0); scrollBy(-view.height / 3) }
            else for (let g = 0; g < 200 && cr > lastRow; ++g) scrollBy(lineH)
        }
        const d = itemOf(cr)
        if (!d) return
        const rc = d.positionToRectangle(doc.cursorCol + input.preedit.length)
        const y = d.y + rc.y
        if (y < 0) scrollBy(y)
        else if (y + rc.height > view.height) scrollBy(y + rc.height - view.height + 16)
        if (!wrap) {
            const x = 14 + rc.x
            if (x - 14 < hx) setHx(x - 14)
            else if (x + 2 > hx + view.width - 16) setHx(x + 2 - view.width + 16)
        }
        updateCaret()
    }

    // ---------- selection, caret ----------
    function applySel(d) {
        let a = 0, b = 0
        if (doc.hasSelection && input.preedit.length === 0) {
            const r = d.row, sr = doc.selStartRow, er = doc.selEndRow
            if (r >= sr && r <= er) {
                a = r === sr ? doc.selStartCol : 0
                b = r === er ? doc.selEndCol : d.length
            }
        }
        if (a === d.sa && b === d.sb) return
        d.sa = a; d.sb = b
        if (a === b) d.deselect(); else d.select(a, b)
    }
    function applySelAll() {
        for (let k = 0; k < rep.count; ++k) { const d = rep.itemAt(k); if (d && d.live) applySel(d) }
    }
    function updateCaret() {
        if (!doc) return
        const d = itemOf(doc.cursorRow)
        if (!d) { caret.shown = false; under.visible = false; return }
        const pl = input.preedit.length
        const rc = d.positionToRectangle(doc.cursorCol + pl)
        caret.x = d.x + rc.x
        caret.y = d.y + rc.y
        caret.height = rc.height
        caret.shown = true
        if (pl > 0) {
            const r0 = d.positionToRectangle(doc.cursorCol)
            under.x = d.x + r0.x
            under.y = d.y + r0.y + r0.height - 1
            under.width = Math.abs(r0.y - rc.y) < 2 ? Math.max(0, rc.x - r0.x) : 0
        }
        under.visible = pl > 0
        input.updateIm()
    }
    function updateBars() {
        if (!doc) return
        const n = doc.rowCount
        const fits = topRow === 0 && lastRow >= n - 1 && bottomY + 16 <= view.height + 0.5 && topOff <= -16
        const vis = Math.max(1, lastRow - topRow + (bottomY > view.height ? 0 : 1))
        vbar.size = fits ? 1 : Math.min(1, vis / n)
        if (!vbar.pressed) {
            const d = itemOf(topRow)
            const frac = d && d.height > 0 ? Math.max(0, Math.min(0.999, topOff / d.height)) : 0
            vbar.position = Math.max(0, Math.min(1 - vbar.size, (topRow + frac) / n))
        }
        const cw = maxW + 30
        hbar.size = wrap || cw <= view.width ? 1 : view.width / cw
        if (!hbar.pressed) hbar.position = wrap ? 0 : Math.min(1 - hbar.size, hx / cw)
    }

    // ---------- keys ----------
    function hitTest(x, y) {
        let best = null, bestDist = 1e12
        for (let k = 0; k < rep.count; ++k) {
            const d = rep.itemAt(k)
            if (!d || !d.live) continue
            const dist = y < d.y ? d.y - y : (y >= d.y + d.height ? y - d.y - d.height + 1 : 0)
            if (dist < bestDist) { bestDist = dist; best = d }
        }
        if (!best) return { row: doc.cursorRow, col: doc.cursorCol }
        const ly = Math.max(0, Math.min(best.height - 1, y - best.y))
        return { row: best.row, col: best.positionAt(x - best.x, ly) }
    }
    function moveV(dir, shift) {
        ensureCursorVisible(false)
        const d = itemOf(doc.cursorRow)
        if (!d) return
        const rc = d.positionToRectangle(doc.cursorCol)
        if (goalX < 0) goalX = rc.x
        const y = rc.y + rc.height / 2 + dir * rc.height
        if (y >= 0 && y < d.height) {
            doc.setCursor(d.row, d.positionAt(goalX, y), shift)
        } else {
            const r2 = d.row + dir
            if (r2 < 0) doc.moveDoc(false, shift)
            else if (r2 >= doc.rowCount) doc.moveDoc(true, shift)
            else {
                if (r2 < topRow) scrollTo(r2, 0)
                for (let g = 0; g < 200 && r2 > lastRow; ++g) scrollBy(lineH)
                const d2 = itemOf(r2)
                if (d2) doc.setCursor(r2, d2.positionAt(goalX, dir < 0 ? d2.height - rc.height / 2 : rc.height / 2), shift)
            }
        }
        ensureCursorVisible(false)
    }
    function pageV(dir, shift) {
        ensureCursorVisible(false)
        const d = itemOf(doc.cursorRow)
        if (!d) return
        const rc = d.positionToRectangle(doc.cursorCol)
        if (goalX < 0) goalX = rc.x
        const y = d.y + rc.y + rc.height / 2
        const before = topRow * 1e6 + topOff
        scrollBy(dir * Math.max(lineH, view.height - lineH))
        if (topRow * 1e6 + topOff === before) { doc.moveDoc(dir > 0, shift); ensureCursorVisible(false); return }
        const p = hitTest(14 - hx + goalX, y)
        doc.setCursor(p.row, p.col, shift)
        ensureCursorVisible(false)
    }
    function homeEnd(end, shift) {
        ensureCursorVisible(false)
        const d = itemOf(doc.cursorRow)
        if (!d) return
        const rc = d.positionToRectangle(doc.cursorCol)
        doc.setCursor(d.row, d.positionAt(end ? 1e7 : 0, rc.y + rc.height / 2), shift)
    }
    function key(e) {
        if (!doc) return
        const ctrl = (e.modifiers & Qt.ControlModifier) !== 0, shift = (e.modifiers & Qt.ShiftModifier) !== 0
        const alt = (e.modifiers & (Qt.AltModifier | Qt.MetaModifier)) !== 0
        if (ctrl && (e.key === Qt.Key_Plus || e.key === Qt.Key_Equal)) { root.zoomBy(0.1); e.accepted = true; return }
        if (ctrl && e.key === Qt.Key_Minus) { root.zoomBy(-0.1); e.accepted = true; return }
        if (ctrl && e.key === Qt.Key_0) { root.zoomReset(); e.accepted = true; return }
        if (alt) return
        let vertical = false
        switch (e.key) {
        case Qt.Key_Left: if (ctrl) doc.moveWord(-1, shift); else doc.moveChar(-1, shift); break
        case Qt.Key_Right: if (ctrl) doc.moveWord(1, shift); else doc.moveChar(1, shift); break
        case Qt.Key_Up: moveV(-1, shift); vertical = true; break
        case Qt.Key_Down: moveV(1, shift); vertical = true; break
        case Qt.Key_PageUp: pageV(-1, shift); vertical = true; break
        case Qt.Key_PageDown: pageV(1, shift); vertical = true; break
        case Qt.Key_Home: if (ctrl) doc.moveDoc(false, shift); else homeEnd(false, shift); break
        case Qt.Key_End: if (ctrl) doc.moveDoc(true, shift); else homeEnd(true, shift); break
        case Qt.Key_Backspace: doc.backspace(ctrl); break
        case Qt.Key_Delete: if (shift) doc.cut(); else doc.deleteForward(ctrl); break
        case Qt.Key_Return:
        case Qt.Key_Enter: doc.insert("\n"); break
        case Qt.Key_Tab: doc.insert("\t"); break
        case Qt.Key_Insert:
            if (ctrl) doc.copy(); else if (shift) doc.paste(); else return
            break
        default:
            if (ctrl) {
                if (e.key === Qt.Key_A) doc.selectAll()
                else if (e.key === Qt.Key_C) doc.copy()
                else if (e.key === Qt.Key_X) doc.cut()
                else if (e.key === Qt.Key_V) doc.paste()
                else if (e.key === Qt.Key_Z) { if (shift) doc.redo(); else doc.undo() }
                else if (e.key === Qt.Key_Y) doc.redo()
                else return
                if (e.key === Qt.Key_A || e.key === Qt.Key_C) { e.accepted = true; return }
            } else if (e.text.length > 0 && e.text.charCodeAt(0) >= 32 && e.text.charCodeAt(0) !== 127) {
                doc.insert(e.text)
            } else return
        }
        e.accepted = true
        if (!vertical) { goalX = -1; ensureCursorVisible(false) }
    }

    Connections {
        target: root.doc
        function onReset() { root.maxW = 0; root.hx = 0; root.invalidate(0, 2147483647); root.relayout(); root.clampEnd() }
        function onRowsChanged(first, last, count) { root.invalidate(first, count ? 2147483647 : last); root.relayout() }
        function onCursorChanged() { root.applySelAll(); root.updateCaret(); blink.on = true; blink.restart(); selSoon.restart() }
        function onEdited() { root.edited() }
        function onFindChanged() { root.invalidate(0, 2147483647); root.relayout() }
        function onFound(ok) { if (ok) { root.goalX = -1; root.ensureCursorVisible(true) } }
        function onLoaded(ok, error) { root.opened(ok, error) }
        function onSaved(token, ok, error, clean) {
            const cb = root._saves[token]
            delete root._saves[token]
            if (cb) cb({ ok: ok, error: error, clean: clean })
        }
    }
    // 주의(성능): 이걸 바꾸면 느려져요 — 선택한 글자 수는 120ms 뒤에 한 번만 물어봐요. 선택이 바뀔 때마다 바로 묻지 않아요.
    Timer { id: selSoon; interval: 120; onTriggered: root.selLength = root.doc ? root.doc.selectedLength() : 0 }
    Timer { id: relaySoon; interval: 0; onTriggered: { root.relayout(); root.clampEnd(); root.ensureBarsHx() } }
    function ensureBarsHx() { if (wrap && hx !== 0) hx = 0 }
    onWrapChanged: { maxW = 0; hx = 0; invalidate(0, 2147483647); relaySoon.restart() }
    onFontPxChanged: { maxW = 0; invalidate(0, 2147483647); relaySoon.restart() }
    onVisibleChanged: if (visible) relaySoon.restart()

    // ---------- the rows ----------
    Item {
        id: view
        anchors.fill: parent
        clip: true
        onHeightChanged: relaySoon.restart()
        onWidthChanged: { if (root.wrap) root.invalidate(0, 2147483647); relaySoon.restart() }

        Repeater {
            id: rep
            model: root.pool
            onCountChanged: relaySoon.restart()
            delegate: TextEdit {
                id: line
                property int row: -1
                property bool live: false
                property int pass: 0
                property int sa: -1
                property int sb: -1
                property var marks: root.none
                visible: live
                x: 14 - root.hx
                width: root.wrap ? Math.max(20, view.width - 30) : implicitWidth
                readOnly: true
                selectByMouse: false
                activeFocusOnPress: false
                persistentSelection: true
                font.family: Theme.mono
                font.pixelSize: root.fontPx
                color: Theme.text1
                selectionColor: Theme.accent
                selectedTextColor: Theme.textOnAccentDark
                wrapMode: root.wrap ? TextEdit.Wrap : TextEdit.NoWrap
                textFormat: TextEdit.PlainText
                tabStopDistance: 4 * fm.advanceWidth(" ")
                onHeightChanged: if (!root.laying && live) relaySoon.restart()
                // other matches: soft accent boxes behind the text (the current one is the selection)
                Repeater {
                    model: line.marks.length >> 1
                    delegate: Rectangle {
                        required property int index
                        readonly property int s: line.marks[2 * index]
                        readonly property int e: line.marks[2 * index + 1]
                        readonly property rect a: line.positionToRectangle(s)
                        readonly property rect b: line.positionToRectangle(e)
                        z: -1
                        visible: Math.abs(a.y - b.y) < 2 && !(line.sa === s && line.sb === e)
                        x: a.x
                        y: a.y
                        width: Math.max(2, b.x - a.x)
                        height: a.height
                        radius: 2
                        color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.30)
                    }
                }
            }
        }

        // composition underline and caret
        Rectangle { id: under; visible: false; height: 1; color: Theme.text1 }
        Rectangle {
            id: caret
            property bool shown: false
            width: 1.5
            color: Theme.text1
            visible: shown && input.activeFocus && blink.on
            Timer { id: blink; property bool on: true; interval: 530; running: input.activeFocus; repeat: true; onTriggered: on = !on }
        }

        LargeInput {
            id: input
            x: caret.x
            y: caret.y
            width: 1
            height: Math.max(1, caret.height)
            focus: true
            onCommitted: (t) => { if (root.doc && !root.doc.busy) { root.doc.insert(t); root.goalX = -1; root.ensureCursorVisible(false) } }
            onPreeditChanged: {
                if (!root.doc) return
                if (preedit.length > 0 && root.doc.hasSelection) root.doc.removeSelection()
                root.invalidate(root.doc.cursorRow, root.doc.cursorRow)
                root.relayout()
                root.applySelAll()
                if (preedit.length > 0) root.ensureCursorVisible(false)
            }
            onActiveFocusChanged: if (!activeFocus) commitPreedit()
            Keys.onPressed: (e) => root.key(e)
        }

        MouseArea {
            id: mouse
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            cursorShape: Qt.IBeamCursor
            property int clicks: 0
            property double lastAt: 0
            property point lastPt: Qt.point(0, 0)
            property point cur: Qt.point(0, 0)
            onPressed: (m) => {
                input.forceActiveFocus()
                if (!root.doc) return
                input.commitPreedit()
                if (m.button === Qt.RightButton) { ctx.popup(); return }
                const now = Date.now()
                clicks = (now - lastAt < 400 && Math.abs(m.x - lastPt.x) < 5 && Math.abs(m.y - lastPt.y) < 5) ? clicks % 3 + 1 : 1
                lastAt = now
                lastPt = Qt.point(m.x, m.y)
                const p = root.hitTest(m.x, m.y)
                root.goalX = -1
                if (clicks === 2) root.doc.selectWord(p.row, p.col)
                else if (clicks === 3) root.doc.selectRow(p.row)
                else root.doc.setCursor(p.row, p.col, (m.modifiers & Qt.ShiftModifier) !== 0)
            }
            onPositionChanged: (m) => {
                if (!(pressedButtons & Qt.LeftButton) || clicks !== 1 || !root.doc) return
                cur = Qt.point(m.x, m.y)
                const p = root.hitTest(m.x, Math.max(0, Math.min(height - 1, m.y)))
                root.doc.setCursor(p.row, p.col, true)
                drag.running = m.y < 0 || m.y > height
            }
            onReleased: drag.stop()
            onWheel: (w) => {
                if (w.modifiers & Qt.ControlModifier) { root.zoomBy(w.angleDelta.y > 0 ? 0.1 : -0.1); return }
                let dy = w.pixelDelta.y !== 0 ? -w.pixelDelta.y : -w.angleDelta.y / 120 * 3 * root.lineH
                let dx = w.pixelDelta.x !== 0 ? -w.pixelDelta.x : -w.angleDelta.x / 120 * 3 * root.lineH
                if ((w.modifiers & Qt.ShiftModifier) && dx === 0) { dx = dy; dy = 0 }
                if (dy !== 0) { root.scrollBy(dy); root.flash() }
                if (dx !== 0 && !root.wrap) { root.setHx(root.hx + dx); root.flash() }
            }
            // dragging a selection beyond the top or bottom edge keeps scrolling
            Timer {
                id: drag
                interval: 40
                repeat: true
                onTriggered: {
                    const y = mouse.cur.y
                    root.scrollBy(y < 0 ? Math.max(-400, y) : Math.min(400, y - mouse.height))
                    const p = root.hitTest(mouse.cur.x, y < 0 ? 0 : mouse.height - 1)
                    root.doc.setCursor(p.row, p.col, true)
                }
            }
        }

        TScrollBar {
            id: vbar
            orientation: Qt.Vertical
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            active: hovered || pressed || barFlash.running
            onPositionChanged: {
                if (!pressed || !root.doc) return
                const v = position * root.doc.rowCount
                const r = Math.max(0, Math.min(root.doc.rowCount - 1, Math.floor(v)))
                root.topRow = r
                root.topOff = v <= 0 ? -16 : (v - r) * root.rowH(r)
                root.relayout()
                root.clampEnd()
            }
        }
        TScrollBar {
            id: hbar
            orientation: Qt.Horizontal
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            active: hovered || pressed || barFlash.running
            onPositionChanged: if (pressed) root.setHx(position * (root.maxW + 30))
        }
        Timer { id: barFlash; interval: 900 }
    }
    function flash() { barFlash.restart() }

    TMenu {
        id: ctx
        TMenuItem { text: qsTr("실행 취소"); iconName: "undo"; shortcut: "Ctrl+Z"; enabled: root.area.canUndo; onTriggered: root.area.undo() }
        TMenuSeparator {}
        TMenuItem { text: qsTr("잘라내기"); iconName: "scissors"; shortcut: "Ctrl+X"; enabled: !!root.doc && root.doc.hasSelection; onTriggered: root.area.cut() }
        TMenuItem { text: qsTr("복사"); iconName: "copy"; shortcut: "Ctrl+C"; enabled: !!root.doc && root.doc.hasSelection; onTriggered: root.area.copy() }
        TMenuItem { text: qsTr("붙여넣기"); iconName: "clipboard"; shortcut: "Ctrl+V"; onTriggered: root.area.paste() }
        TMenuItem { text: qsTr("삭제"); iconName: "trash"; shortcut: "Del"; enabled: !!root.doc && root.doc.hasSelection; onTriggered: root.act(() => root.doc.removeSelection()) }
        TMenuSeparator {}
        TMenuItem { text: qsTr("모두 선택"); shortcut: "Ctrl+A"; onTriggered: root.area.selectAll() }
    }
}
