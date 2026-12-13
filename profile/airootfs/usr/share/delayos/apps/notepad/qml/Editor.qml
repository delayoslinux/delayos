// 하는 일: 보통 크기 파일용 글 편집 칸이에요. 커서, 찾은 글자 표시, 스크롤을 맡아요.
// 부르는 곳: notepad/qml/Main.qml.
import QtQuick
import QtQuick.Templates as T
import DelayUI

// One document: monospace editor (14 px, padding 16), accent selection with dark text,
// match highlights for the find bar.
Item {
    id: root
    property alias text: area.text
    property alias area: area
    property real zoom: 1.0
    property bool wrap: true
    property var matches: []          // [{s, e}] from the find bar
    property int currentMatch: -1
    signal edited()

    function focusEditor() { area.forceActiveFocus() }
    // 주의(성능): 이걸 바꾸면 느려져요 — 줄/칸은 파이썬 쪽이 계산해요. JS로 전체 글을 쪼개면 키마다 수십 ms가 걸려요.
    // asked on every cursor move: the backend looks the block up in the QTextDocument (O(log n)); the old
    // JS version copied the whole text out of the document and split it, tens of ms per key in a large file
    function lineCol() {
        const r = backend.lineCol(area.textDocument, area.cursorPosition)
        return { line: r[0], col: r[1] }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: root.wrap ? width : Math.max(width, area.implicitWidth)
        contentHeight: area.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: TScrollBar {}
        T.ScrollBar.horizontal: TScrollBar {}

        function ensureVisible(r) {
            if (contentX >= r.x) contentX = r.x
            else if (contentX + width <= r.x + r.width) contentX = r.x + r.width - width
            if (contentY >= r.y) contentY = r.y
            else if (contentY + height <= r.y + r.height) contentY = r.y + r.height - height + 16
        }

        // other matches: soft accent boxes (the current one is the selection)
        Repeater {
            // 주의(성능): 이걸 바꾸면 느려져요 — 찾은 곳이 400개를 넘으면 표시 상자를 그리지 않아요.
            model: root.matches.length > 400 ? [] : root.matches
            delegate: Rectangle {
                required property var modelData
                required property int index
                // contentWidth / contentHeight: read so the boxes follow a new line layout (window resized,
                // wrap or zoom changed); they stayed where the text had been
                readonly property rect a: (area.contentWidth, area.contentHeight, area.positionToRectangle(modelData.s))
                readonly property rect b: (area.contentWidth, area.contentHeight, area.positionToRectangle(modelData.e))
                visible: index !== root.currentMatch && Math.abs(a.y - b.y) < 2 && area.length >= 0
                x: area.x + a.x
                y: area.y + a.y
                width: Math.max(2, b.x - a.x)
                height: a.height
                radius: 2
                color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.30)
            }
        }

        T.TextArea {
            id: area
            width: root.wrap ? flick.width : Math.max(flick.width, implicitWidth)
            // T.TextArea has no implicit size of its own: without these the item is 0 px tall and nothing paints
            implicitWidth: contentWidth + leftPadding + rightPadding
            implicitHeight: contentHeight + topPadding + bottomPadding
            height: Math.max(flick.height, implicitHeight)
            topPadding: 16
            bottomPadding: 16
            leftPadding: 14
            rightPadding: 16
            font.family: Theme.mono
            font.pixelSize: Math.round(14 * root.zoom)
            color: Theme.text1
            selectionColor: Theme.accent
            selectedTextColor: Theme.textOnAccentDark
            selectByMouse: true
            persistentSelection: true
            wrapMode: root.wrap ? TextEdit.Wrap : TextEdit.NoWrap
            textFormat: TextEdit.PlainText
            tabStopDistance: 4 * fm.advanceWidth(" ")
            cursorDelegate: Rectangle {
                width: 1.5
                color: Theme.text1
                visible: area.activeFocus && blink.on
                Timer { id: blink; property bool on: true; interval: 530; running: area.activeFocus; repeat: true; onTriggered: on = !on }
                Connections { target: area; function onCursorPositionChanged() { blink.on = true; blink.restart() } }
            }
            // 주의(성능): 이걸 바꾸면 느려져요 — Qt 기본 커서 깜빡임을 꺼요. 켜 두면 0.5초마다 창 전체를 다시 그려요.
            // Qt's own caret blink keeps running under a cursorDelegate: it repainted the window every 500 ms
            // with nothing changed, on top of the delegate's own blink (4 to 5 frames a second while the editor
            // had the focus, instead of 2). The delegate does not depend on it; switch it off once focused.
            onActiveFocusChanged: if (activeFocus) Qt.callLater(function() { area.cursorVisible = false })
            onCursorRectangleChanged: flick.ensureVisible(cursorRectangle)
            onTextChanged: root.edited()
            Keys.onPressed: (e) => {
                if ((e.modifiers & Qt.ControlModifier) && (e.key === Qt.Key_Plus || e.key === Qt.Key_Equal)) { root.zoomBy(0.1); e.accepted = true }
                else if ((e.modifiers & Qt.ControlModifier) && e.key === Qt.Key_Minus) { root.zoomBy(-0.1); e.accepted = true }
                else if ((e.modifiers & Qt.ControlModifier) && e.key === Qt.Key_0) { root.zoomReset(); e.accepted = true }
            }
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: (ev) => ctx.popup()
            }
            FontMetrics { id: fm; font: area.font }
        }

        WheelHandler {
            acceptedModifiers: Qt.ControlModifier
            onWheel: (ev) => root.zoomBy(ev.angleDelta.y > 0 ? 0.1 : -0.1)
        }
    }

    signal zoomBy(real d)
    signal zoomReset()

    // (selectionEnd > selectionStart, not selectedText.length: that copied the selected text out of the document
    // at every selection change, for each of the three items, while the menu was closed)
    TMenu {
        id: ctx
        TMenuItem { text: qsTr("실행 취소"); iconName: "undo"; shortcut: "Ctrl+Z"; enabled: area.canUndo; onTriggered: area.undo() }
        TMenuSeparator {}
        TMenuItem { text: qsTr("잘라내기"); iconName: "scissors"; shortcut: "Ctrl+X"; enabled: area.selectionEnd > area.selectionStart; onTriggered: area.cut() }
        TMenuItem { text: qsTr("복사"); iconName: "copy"; shortcut: "Ctrl+C"; enabled: area.selectionEnd > area.selectionStart; onTriggered: area.copy() }
        TMenuItem { text: qsTr("붙여넣기"); iconName: "clipboard"; shortcut: "Ctrl+V"; enabled: area.canPaste; onTriggered: area.paste() }
        TMenuItem { text: qsTr("삭제"); iconName: "trash"; shortcut: "Del"; enabled: area.selectionEnd > area.selectionStart; onTriggered: area.remove(area.selectionStart, area.selectionEnd) }
        TMenuSeparator {}
        TMenuItem { text: qsTr("모두 선택"); shortcut: "Ctrl+A"; onTriggered: area.selectAll() }
    }
}
