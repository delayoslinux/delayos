// 하는 일: 찾기와 바꾸기 막대예요. 찾은 곳 목록을 만들어 편집 칸에 넘겨요.
// 부르는 곳: notepad/qml/Main.qml.
import QtQuick
import DelayUI

// Find / replace card (§9.3): floating top-right, 360×84, glass-dark look, radius 10.
Rectangle {
    id: root
    property var editor: null           // Editor.qml
    property bool replaceMode: true
    property bool matchCase: false
    property bool useRegex: false
    property var matches: []
    property int current: -1
    property alias findText: findField.text
    // a large document (LargeEditor.qml): the search runs in the backend, over the document's rows, in a
    // thread; there is no list of all matches here, only their number and the ordinal of the selected one
    readonly property bool big: !!editor && editor.large === true
    property int bigCount: 0
    property int bigIndex: 0
    readonly property bool hasMatch: big ? bigCount > 0 : matches.length > 0
    signal replacedAll(int count)
    onBigChanged: if (visible) { matches = []; current = -1; bigCount = 0; bigIndex = 0; recompute(false) }
    // Another tab while the bar is open: the matches were the old document's offsets (F3 / 바꾸기 then
    // selected and replaced arbitrary text in the new one) and the old editor kept its highlight boxes.
    property var _prevEditor: null
    property bool _prevBig: false
    onEditorChanged: {
        const old = _prevEditor, oldBig = _prevBig
        const nowBig = !!editor && editor.large === true
        _prevEditor = editor
        _prevBig = nowBig
        if (old === editor) return
        if (old) {
            try {
                if (oldBig) { if (old.doc) old.doc.setFind("", false, false); old.regexNote = false }
                else old.matches = []
            } catch (e) {}          // the tab was closed
        }
        if (visible && editor && nowBig === oldBig) {
            // (a switch between a small and a large document is handled by onBigChanged)
            matches = []; current = -1; bigCount = 0; bigIndex = 0; recompute(false)
        }
    }

    width: 360
    height: replaceMode ? 84 : 48
    radius: Theme.rMd
    color: Theme.popupBg
    border.width: 1
    border.color: Theme.popupRim
    visible: false

    function open(withReplace) {
        replaceMode = withReplace
        visible = true
        if (big) {
            const s = editor.doc.selectedText(200)
            if (s.length > 0 && s.indexOf("\n") < 0) findField.text = s
        } else if (editor && editor.area.selectedText.length > 0 && editor.area.selectedText.indexOf("\n") < 0)
            findField.text = editor.area.selectedText
        findField.forceActiveFocus()
        findField.selectAll()
        recompute(true)
    }
    function close() {
        visible = false
        matches = []
        current = -1
        bigCount = 0
        bigIndex = 0
        if (big) { editor.doc.setFind("", false, false); editor.regexNote = false; editor.focusEditor() }
        else if (editor) { editor.matches = []; editor.focusEditor() }
    }
    function _re() {
        if (findField.text.length === 0) return null
        try {
            // 정규식 모드가 아니면 특수 문자 앞에 \를 붙여 글자 그대로 찾아요.
            const src = useRegex ? findField.text : findField.text.replace(/[.*+?^${}()|[\]\\]/g, "\\$&")
            return new RegExp(src, matchCase ? "g" : "gi")
        } catch (e) { return null }
    }
    function recompute(selectNearest) {
        if (!editor) return
        if (big) {
            const ok = editor.doc.setFind(findField.text, matchCase, useRegex)
            editor.regexNote = useRegex
            bigIndex = 0
            if (!ok || findField.text.length === 0) { bigCount = 0; return }
            if (selectNearest) editor.doc.findNext(true, true)      // found() -> the count follows
            else editor.doc.countMatches()
            return
        }
        const re = _re()
        const out = []
        if (re) {
            const t = editor.text
            let m
            while ((m = re.exec(t)) !== null && out.length < 5000) {
                if (m[0].length === 0) { re.lastIndex++; continue }
                out.push({ s: m.index, e: m.index + m[0].length })
            }
        }
        // 주의(성능): 이걸 바꾸면 느려져요 — 결과가 같으면 배열을 그대로 둬요. 새로 넣으면 표시 상자를 400개까지 다시 만들어요.
        // the same matches as before (typing away from them, 150 ms after each key): the arrays are kept, so the
        // editor keeps its highlight boxes instead of building up to 400 of them again
        let same = out.length === matches.length && editor.matches === matches
        for (let i = 0; same && i < out.length; i++)
            same = out[i].s === matches[i].s && out[i].e === matches[i].e
        if (!same) {
            matches = out
            editor.matches = out
        }
        if (selectNearest) {
            const pos = editor.area.selectionStart
            let idx = out.findIndex(o => o.s >= pos)
            current = out.length ? (idx < 0 ? 0 : idx) : -1
            _select()
        } else if (current >= out.length) {
            current = out.length - 1
        }
        editor.currentMatch = current
    }
    function _select() {
        editor.currentMatch = current
        if (current >= 0) editor.area.select(matches[current].s, matches[current].e)
    }
    function next() { if (big) { editor.doc.findNext(true, false); return } if (!matches.length) return; current = (current + 1) % matches.length; _select() }
    function prev() { if (big) { editor.doc.findNext(false, false); return } if (!matches.length) return; current = (current - 1 + matches.length) % matches.length; _select() }
    function replaceOne() {
        if (big) { editor.doc.replaceCurrent(replaceField.text); editor.doc.findNext(true, false); return }
        if (current < 0 || !matches.length) return
        const m = matches[current]
        let rep = replaceField.text
        if (useRegex) {
            const re = _re()
            rep = editor.text.substring(m.s, m.e).replace(new RegExp(re.source, re.flags.replace("g", "")), replaceField.text)
        }
        editor.area.remove(m.s, m.e)
        editor.area.insert(m.s, rep)
        editor.area.cursorPosition = m.s + rep.length
        recompute(true)
    }
    function replaceAll() {
        if (big) { editor.doc.replaceAll(replaceField.text); return }
        const re = _re()
        if (!re || !editor) return
        // the same toast as a large document (Main: onReplacedAll): how many, or "바꿀 내용이 없어요."
        const n = (editor.text.match(re) || []).length
        if (n === 0) { root.replacedAll(0); return }
        const pos = editor.area.cursorPosition
        const t = editor.text.replace(re, useRegex ? replaceField.text : () => replaceField.text)
        editor.area.selectAll()
        editor.area.remove(0, editor.text.length)
        editor.area.insert(0, t)
        editor.area.cursorPosition = Math.min(pos, t.length)
        recompute(false)
        root.replacedAll(n)
    }

    Connections {
        target: root.editor
        enabled: root.visible
        function onEdited() { refresh.restart() }
    }
    // 주의(성능): 이걸 바꾸면 느려져요 — 글을 고친 뒤 150ms 기다렸다 다시 찾아요. 키마다 찾으면 입력이 늦어져요.
    Timer { id: refresh; interval: 150; onTriggered: root.recompute(false) }
    Connections {
        target: root.big ? root.editor.doc : null
        enabled: root.visible
        function onFound(ok) { if (ok) root.editor.doc.countMatches(); else { root.bigCount = 0; root.bigIndex = 0 } }
        function onFindStats(total, index) { root.bigCount = total; root.bigIndex = index }
        function onReplaced(count) { root.replacedAll(count); root.recompute(false) }
    }

    Keys.onEscapePressed: close()

    Column {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 8

        Row {
            spacing: 4
            TIconButton {
                box: 28; iconSize: 14
                iconName: root.replaceMode ? "chevron-up" : "chevron-down"
                tip: root.replaceMode ? qsTr("바꾸기 숨기기") : qsTr("바꾸기 표시")
                onClicked: root.replaceMode = !root.replaceMode
            }
            TField {
                id: findField
                width: 186; height: 30
                underline: true
                placeholderText: qsTr("찾기")
                onTextChanged: root.recompute(true)
                Keys.onReturnPressed: (e) => (e.modifiers & Qt.ShiftModifier) ? root.prev() : root.next()
                Keys.onEscapePressed: root.close()
            }
            TIconButton { box: 28; iconSize: 14; iconName: "arrow-up"; tip: qsTr("이전 찾기 (Shift+F3)"); enabled: root.hasMatch; onClicked: root.prev() }
            TIconButton { box: 28; iconSize: 14; iconName: "arrow-down"; tip: qsTr("다음 찾기 (F3)"); enabled: root.hasMatch; onClicked: root.next() }
            TIconButton {
                box: 28; iconSize: 14; iconName: "sliders"; tip: qsTr("찾기 옵션")
                checked: root.matchCase || root.useRegex
                onClicked: opts.popup(this, 0, height + 4)
            }
            TIconButton { box: 28; iconSize: 14; iconName: "x"; tip: qsTr("닫기 (Esc)"); onClicked: root.close() }
        }
        Row {
            visible: root.replaceMode
            spacing: 4
            Item { width: 28; height: 1 }
            TField {
                id: replaceField
                width: 160; height: 30
                placeholderText: qsTr("찾기|바꾸기").split("|")[1]
                Keys.onReturnPressed: root.replaceOne()
                Keys.onEscapePressed: root.close()
            }
            TButton { variant: "ghost"; text: qsTr("찾기|바꾸기").split("|")[1]; implicitHeight: 30; enabled: root.hasMatch; onClicked: root.replaceOne() }
            TButton { variant: "ghost"; text: qsTr("모두 바꾸기"); implicitHeight: 30; enabled: root.hasMatch; onClicked: root.replaceAll() }
        }
    }

    Text {
        visible: findField.text.length > 0
        anchors.right: parent.right
        anchors.rightMargin: 8 + 28 * 4 + 16 + 6
        y: 8 + 7
        text: root.big ? (root.bigCount ? (root.bigIndex > 0 ? root.bigIndex + "/" + root.bigCount : qsTr("%1개").arg(root.bigCount)) : qsTr("결과 없음"))
                      : root.matches.length ? (root.current + 1) + "/" + root.matches.length : qsTr("결과 없음")
        font.family: Theme.font
        font.pixelSize: 11
        color: Theme.text3
    }

    TMenu {
        id: opts
        minWidth: 180
        TMenuItem { text: qsTr("대/소문자 구분"); checkable: true; checked: root.matchCase; onTriggered: { root.matchCase = checked; root.recompute(true) } }
        TMenuItem { text: qsTr("정규식 사용"); checkable: true; checked: root.useRegex; onTriggered: { root.useRegex = checked; root.recompute(true) } }
    }
}
