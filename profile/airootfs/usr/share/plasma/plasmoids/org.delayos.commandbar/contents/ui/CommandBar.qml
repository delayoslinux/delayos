// 하는 일: 검색 창(Win+S)의 내용이에요. 입력 칸, 추천 앱, 검색 결과, ">명령" 실행.
// 부르는 곳: plasmoids/org.delayos.commandbar/contents/ui/main.qml (LazyPopup).
import QtQuick
import org.kde.plasma.private.kicker as Kicker
import DelayUI
import DelayShell
import "hangul.js" as Hangul

// §5: 644 px wide glass bar, 48 px field with an "Enter" chip, 52 px rows.
// No query: suggested (recently used) apps. ">cmd": run cmd in the terminal.
PopupWindow {
    id: bar
    panelWidth: 644
    panelHeight: 6 + 48 + (shownCount > 0 ? 7 + shownCount * 52 + 6 : 6)
    readonly property int shownCount: rows !== null ? Math.min(rows.length, 8) : Math.min(suggestModel.count, 8)
    radius: Theme.rPopup

    readonly property string q: field.input.displayText   // includes the Hangul syllable being composed
    readonly property bool isCommand: q.startsWith(">")
    readonly property string command: isCommand ? q.substring(1).trim() : ""
    property int current: 0

    onAboutToShow: { field.clear(); current = 0; _lastQuery = ""; _own = false; _ownKeys = "" }
    onShownChanged: if (shown) field.focusInput()
    // What is typed on the empty desktop arrives as a growing text ("1", then "12"), one D-Bus call each,
    // and once the bar has the focus the next keys go straight into the field. A call that is still on
    // its way then must not wipe those keys out ("12*3" came out as "123"): they are kept behind it.
    //
    // With the Hangul input method on, the desktop's keys are Latin letters all the same (krunner-shim.py
    // marks such a text with a leading U+001E), and the keys that follow would go through the input
    // method, which knows nothing of the first ones: "안녕" (d k s s u d) came out as "dk" + "ㄴ녕".
    // So for that first word the bar does the input method's work itself (hangul.js): the field is
    // read-only, which keeps the input method out, the letter keys are collected and the field shows the
    // Hangul they make. The first other key (space, Backspace, an arrow, the Hangul key, ...)
    // ends it, and the input method has the field again.
    property string _lastQuery: ""      // the last text received from outside
    property bool _own: false           // composing Hangul here
    property string _ownKeys: ""        // letter keys typed into the bar meanwhile
    function setQuery(t) {
        const hangul = t.charCodeAt(0) === 0x1e
        if (hangul)
            t = t.slice(1)
        let typed = ""
        if (_lastQuery !== "" && t.indexOf(_lastQuery) === 0) {
            if (_own && hangul)
                typed = _ownKeys
            else if (!_own && !hangul && field.text.indexOf(_lastQuery) === 0)
                typed = field.text.slice(_lastQuery.length)
        }
        _lastQuery = t
        _own = hangul
        _ownKeys = hangul ? typed : ""
        field.text = hangul ? Hangul.compose(Hangul.fromKeys(t + typed)) : t + typed
        field.input.cursorPosition = field.text.length
    }
    function ownKey(event) {
        if (!_own)
            return
        const c = event.text
        if (c.length === 1 && ((c >= "a" && c <= "z") || (c >= "A" && c <= "Z"))
                && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
            _ownKeys += c
            field.text = Hangul.compose(Hangul.fromKeys(_lastQuery + _ownKeys))
            field.input.cursorPosition = field.text.length
            event.accepted = true
        } else if (event.key !== Qt.Key_Shift) {
            _own = false                // this key and all later ones are the field's (and the input method's)
        }
    }
    // 읽기 전용으로 두면 입력기(IME)가 끼어들지 못해요. 바탕 화면에서 시작한 첫 단어의 한글은 hangul.js 로 직접 조합해요
    Binding { target: field.input; property: "readOnly"; value: bar._own }
    // back to the input method: it is attached to a field when the field gets the focus
    on_OwnChanged: if (!_own) Qt.callLater(() => { if (bar.shown) { field.input.focus = false; field.focusInput(); Qt.inputMethod.update(Qt.ImQueryAll) } })
    Binding { target: field.input; property: "cursorVisible"; value: true; when: bar._own }
    Connections {
        target: field.input
        function onActiveFocusChanged() { if (!field.input.activeFocus) bar._own = false }
    }
    Runner { id: runner }
    SearchModel {
        id: sm
        query: !bar.isCommand ? bar.q : ""
        maxRows: 7           // + the web row = 8, the most the bar shows (shownCount): with 8 the web row was cut off
        onRowsChanged: bar.current = 0
        onDone: bar.close()
    }
    // suggestions when the field is empty
    Kicker.RecentUsageModel {
        id: recentApps
        shownItems: Kicker.RecentUsageModel.OnlyApps
        ordering: Kicker.RecentUsageModel.Popular
    }
    Kicker.SimpleFavoritesModel {
        id: favs
        favorites: {
            let all = []
            for (const k of ["files", "notepad", "calculator", "settings", "taskmanager", "terminal", "android", "snip"])
                all.push(Metrics.apps[k][0], Metrics.apps[k][1])
            return all.filter(x => x !== undefined)
        }
    }
    readonly property var suggestModel: recentApps.count > 0 ? recentApps : favs

    // the rows actually shown
    readonly property var rows: {
        if (isCommand)
            return command.length ? [{ title: command, subtitle: Tr.t("터미널에서 실행"), glyph: "code", icon: "" }] : []
        if (q.trim().length)
            return sm.rows
        return null   // suggestions: rendered from suggestModel
    }

    function activate(i) {
        if (isCommand) {
            if (command.length) {
                runner.launch("delay-run-in-terminal " + runner.q(command))
                bar.close()
            }
        } else if (q.trim().length) {
            sm.activate(i)
        } else if (i < shownCount) {
            suggestModel.trigger(i, "", null)
            bar.close()
        }
    }

    FocusScope {
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: bar.close()

        SearchField {
            id: field
            x: 6
            y: 6
            width: parent.width - 12
            height: 48
            framed: false
            fontSize: 14
            iconSize: 16
            leftInset: 12
            showEnterChip: true
            placeholder: Tr.t("앱, 설정, 웹 검색")
            focus: true
            onTextChanged: bar.current = 0
            onAccepted: bar.activate(bar.current)
            input.Keys.onPressed: (event) => bar.ownKey(event)
            input.Keys.onDownPressed: list.move(1)
            input.Keys.onUpPressed: list.move(-1)
            input.Keys.onTabPressed: list.move(1)
        }
        Rectangle {
            visible: list.count > 0
            x: 1
            y: 6 + 48 + 3
            width: parent.width - 2
            height: 1
            color: Qt.rgba(1, 1, 1, Theme.dark ? 0.06 : 0.4)
        }
        ListView {
            id: list
            x: 6
            y: 6 + 48 + 7
            width: parent.width - 12
            height: bar.shownCount * 52
            clip: true
            interactive: false
            // typed text: 8 fixed slots filled from the rows (a key changes their content, ResultRow swaps it
            // in place; before, every key destroyed and built all rows); empty field: the suggestions model
            // 주의(성능): 이걸 바꾸면 느려져요 — 고정 8칸에 내용만 채워요. 결과 배열을 모델로 쓰면 키마다 모든 줄을 새로 만들어요
            model: bar.rows !== null ? 8 : bar.suggestModel
            currentIndex: bar.current
            function move(d) { const n = bar.shownCount; if (n > 0) bar.current = (bar.current + d + n) % n }
            // one selection pill that slides between the rows (translation), the ↵ glyph marks the row at once
            highlight: Rectangle { radius: Theme.rMd; color: Theme.accentSoft; visible: bar.shownCount > 0 }
            highlightFollowsCurrentItem: true
            highlightMoveDuration: Theme.slideMs
            highlightMoveVelocity: -1
            highlightResizeDuration: 0
            delegate: ResultRow {
                required property int index
                required property var model
                readonly property var row: bar.rows !== null ? bar.rows[index] : null
                visible: bar.rows === null || row !== undefined
                width: list.width
                height: 52
                tileSize: 32
                iconSize: 32
                leftPad: 10
                title: row ? row.title : bar.rows === null ? (model.display || "") : ""
                subtitle: row ? row.subtitle : bar.rows === null ? (model.description || "") : ""
                glyph: row ? row.glyph : ""
                icon: row ? row.icon : bar.rows === null ? model.decoration : ""
                selected: index === bar.current
                selectionDrawn: true
                delay: index * Theme.staggerMs
                onClicked: bar.activate(index)
                onHovered: bar.current = index
                // results rise in: rows made while the bar is open (the list grows, or the field went from
                // empty to typed) settle in with the cascade; at popup open nothing moves
                Component.onCompleted: if (bar.shown && title !== "") swap(delay)
            }
        }
    }
}
