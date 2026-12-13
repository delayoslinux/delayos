// 하는 일: 메모장 창이에요. 탭, 메뉴, 상태 줄을 그리고 파일 열기/저장과 탭 상태 복원을 맡아요.
// 부르는 곳: notepad/main.py.
import QtQuick
import QtQuick.Dialogs
import DelayUI

// 메모장 (§9.3): tabs, File/Edit/View menus, monospace editor, find/replace, status bar.
// Closing the window never prompts: tabs and unsaved text come back on the next launch.
TWindow {
    id: win
    width: 980
    height: 640
    minimumWidth: 520
    minimumHeight: 260
    title: (tabs.count ? tabs.get(cur).title : qsTr("제목 없음")) + qsTr(" - 메모장")

    property int cur: 0
    property real zoom: 1.0
    property bool wrap: true
    property bool statusBar: true
    property int untitledSeq: 0
    // each tab's editor sits in a Loader: Editor.qml, or LargeEditor.qml for a large file (see openLarge)
    readonly property var ed: edRep.count > cur && edRep.itemAt(cur) ? edRep.itemAt(cur).item : null
    function edAt(i) { const l = edRep.itemAt(i); return l ? l.item : null }

    ListModel { id: tabs }   // title, path, dirty, eol, encoding, initText, pending, large, uid

    // ---------- tab management ----------
    function newUid() { return Date.now().toString(36) + Math.floor(Math.random() * 1e6).toString(36) }
    function newTab(title, path, text, eol, enc, dirty, uid) {
        tabs.append({ title: title || qsTr("제목 없음"), path: path || "", dirty: !!dirty,
                      eol: eol || "LF", encoding: enc || "UTF-8", initText: text || "", pending: false, large: false,
                      uid: uid || newUid() })
        cur = tabs.count - 1
        Qt.callLater(() => { if (ed) ed.focusEditor() })
    }
    function openPath(p) {
        p = backend.localPath(p)        // a file:// URL from the command line: tabs keep local paths, so it matches an open tab
        for (let i = 0; i < tabs.count; ++i)
            if (tabs.get(i).path === p) { cur = i; return }
        const size = backend.fileSize(p)
        if (size > win.largeFile) { openLarge(p, null, ""); return }
        if (size > win.bigFile) { openLater(p, null); return }
        const r = backend.readFile(p)
        if (!r.ok) { win.toast.show(qsTr("파일을 열 수 없어요: %1").arg(r.error), "x-circle"); return }
        // reuse a single empty untitled tab
        if (tabs.count === 1 && !tabs.get(0).path && !tabs.get(0).dirty && !tabs.get(0).large && edAt(0) && edAt(0).text.length === 0) {
            tabs.set(0, { title: r.name, path: r.path, dirty: false, eol: r.eol, encoding: r.encoding, initText: "", pending: false, uid: tabs.get(0).uid })
            edAt(0).load(r.text)
            cur = 0
            return
        }
        newTab(r.name, r.path, r.text, r.eol, r.encoding, false)
    }
    // A big file: its tab is there at once (the window does not wait for the file), the file is read in a
    // thread, and the editor takes the text when it has arrived. Until then the tab cannot be typed into.
    // 1MB가 기준이에요. 이보다 큰 파일은 스레드에서 읽고, 이보다 긴 저장 안 한 글은 따로 파일에 보관해요.
    readonly property int bigFile: 1000000          // bytes; also: unsaved text above this goes to a file of its own
    function openLater(p, t) {
        const path = backend.localPath(p)
        newTab(t ? t.title : backend.baseName(path), path, "", t ? t.eol : "LF", t ? t.encoding : "UTF-8", false)
        tabs.setProperty(tabs.count - 1, "pending", true)
        win.toast.show(qsTr("파일을 여는 중이에요…"), "file-text")
        backend.readFileAsync(path)
    }
    // A large file (above `largeFile` bytes): Qt Quick's TextEdit lays out the whole document, which froze
    // the window for seconds at 50 MB and cost 30 to 100 ms per key. Such a file gets LargeEditor.qml: the
    // text stays in the backend (bigdoc.py) and only the rows on screen are laid out. Up to `largeFile`
    // everything is as before. Measured in the test VM: TextEdit answers a key in 1 to 8 ms at 1 MB, 2 to
    // 11 ms at 2 MB and 5 to 18 ms at 5 MB (16 ms is one frame).
    readonly property int largeFile: 2000000
    // t: a tab of the saved session (title, eol, encoding, dirty); stashKey: its unsaved text is in that stash file
    function openLarge(p, t, stashKey) {
        const path = p ? backend.localPath(p) : ""
        tabs.append({ title: t ? t.title : backend.baseName(path), path: path, dirty: t ? !!t.dirty : false,
                      eol: (t && t.eol) || "LF", encoding: (t && t.encoding) || "UTF-8", initText: "", pending: true,
                      large: true, uid: stashKey || newUid() })
        cur = tabs.count - 1
        const e = edAt(cur)
        if (!e) {       // LargeEditor.qml did not load
            tabs.remove(cur)
            cur = Math.max(0, tabs.count - 1)
            win.toast.show(qsTr("파일을 열 수 없어요."), "x-circle")
            return
        }
        e.fromStash = stashKey || ""
        win.toast.show(qsTr("파일을 여는 중이에요…"), "file-text")
        e.openFile(stashKey ? backend.stashPath(stashKey) : path)
        Qt.callLater(() => { if (ed) ed.focusEditor() })
    }
    Connections {
        target: backend
        function onFileRead(path, r) {
            for (let i = 0; i < tabs.count; ++i) {
                if (tabs.get(i).path !== path || !tabs.get(i).pending || tabs.get(i).large) continue
                if (!r.ok) { win.toast.show(qsTr("파일을 열 수 없어요: %1").arg(r.error), "x-circle"); tabs.setProperty(i, "pending", false); closeTab(i, true); return }
                tabs.set(i, { title: r.name, path: r.path, dirty: false, eol: r.eol, encoding: r.encoding, initText: "", pending: false, uid: tabs.get(i).uid })
                if (edAt(i)) edAt(i).load(r.text)
                return
            }
        }
    }
    function closeTab(i, force) {
        if (i < 0 || i >= tabs.count) return
        const t = tabs.get(i)
        if (!force && t.dirty && edAt(i) && (t.large ? edAt(i).area.length : edAt(i).text.length) > 0) {
            cur = i
            askSave.tabIndex = i
            askSave.text = qsTr("“%1”의 변경 내용을 저장할까요?").arg(t.title)
            askSave.open()
            return
        }
        const newCur = i < cur ? cur - 1 : Math.min(cur, tabs.count - 2)
        tabs.remove(i)
        if (tabs.count === 0) { saveSession(); Qt.quit(); return }
        cur = Math.max(0, newCur)
        saveSession()
    }
    function save(i, then) {
        const t = tabs.get(i)
        // still being read: the editor is empty, writing it would replace the file on disk with nothing
        if (t.pending) { win.toast.show(qsTr("아직 파일을 여는 중이에요. 다 열린 뒤에 저장하세요."), "x-circle"); return }
        if (!t.path) { saveAs(i, then); return }
        if (t.large) {
            // written in a thread from a snapshot of the rows; typing may go on meanwhile
            const uid = t.uid
            win.toast.show(qsTr("저장하는 중이에요…"), "save")
            edAt(i).saveTo(t.path, t.eol, t.encoding, (res) => {
                let k = -1
                for (let j = 0; j < tabs.count; ++j) if (tabs.get(j).uid === uid) k = j
                if (!res.ok) { win.toast.show(qsTr("저장하지 못했어요: %1").arg(res.error), "x-circle"); return }
                if (k < 0) return
                if (res.clean) tabs.setProperty(k, "dirty", false)
                win.toast.show(qsTr("저장했어요."), "check")
                if (then) then()
            })
            return
        }
        const r = backend.writeFile(t.path, edAt(i).text, t.eol, t.encoding)
        if (!r.ok) { win.toast.show(qsTr("저장하지 못했어요: %1").arg(r.error), "x-circle"); return }
        tabs.setProperty(i, "dirty", false)
        win.toast.show(qsTr("저장했어요."), "check")       // as for a large file
        if (then) then()
    }
    function saveAs(i, then) {
        if (tabs.get(i).pending) { win.toast.show(qsTr("아직 파일을 여는 중이에요. 다 열린 뒤에 저장하세요."), "x-circle"); return }
        saveDlg.tabIndex = i
        saveDlg.then = then || null
        const t = tabs.get(i)
        // percent-encoded: a "#" or "%" in a name was read as a URL fragment / escape (the dialog proposed "a" for "a#b.txt")
        const enc = (s) => s.split("/").map(encodeURIComponent).join("/")
        saveDlg.selectedFile = t.path ? "file://" + enc(t.path) : backend.documentsUrl() + "/" + enc((t.title === "제목 없음" || t.title === qsTr("제목 없음")) ? qsTr("제목 없음.txt") : t.title)
        saveDlg.open()
    }
    function insertTimeDate() {
        if (!ed) return
        const s = Qt.formatDateTime(new Date(), "AP h:mm yyyy-MM-dd").replace("AM", qsTr("오전")).replace("PM", qsTr("오후"))
        if (ed.large) { ed.insertText(s); return }
        ed.area.remove(ed.area.selectionStart, ed.area.selectionEnd)
        ed.area.insert(ed.area.cursorPosition, s)
    }

    // ---------- session ----------
    // Unsaved text is part of the session. Up to `bigFile` characters it is written into the session file as
    // before. Above that it goes into a file of its own (stash), written by the backend in a thread and only
    // when the text has changed since the last time, at most every 30 s while typing goes on: the session
    // file used to take a copy of the whole document (50 MB and a second of frozen window) 3 s after every edit.
    function saveSession(force) {
        const out = { cur: cur, zoom: zoom, wrap: wrap, statusBar: statusBar, tabs: [] }
        const keep = []
        for (let i = 0; i < tabs.count; ++i) {
            const t = tabs.get(i)
            const e = edAt(i)
            const unsaved = (t.dirty || !t.path) && !t.pending
            let text = null, stash = ""
            if (t.pending && e && e.large && e.fromStash) {
                stash = e.fromStash             // still being read from its stash file: keep the file
                keep.push(stash)
            } else if (unsaved && e && e.area.length > win.bigFile) {
                stash = t.uid
                keep.push(stash)
                if (e.stashedRev !== e.rev && (force === true || Date.now() - e.stashedAt > 30000)) {
                    if (e.large) backend.stashDoc(stash, e.doc, force === true)
                    else backend.stashText(stash, e.area.textDocument, force === true)
                    e.stashedRev = e.rev
                    e.stashedAt = Date.now()
                } else if (e.stashedRev !== e.rev) {
                    sessionSoon.restart()
                }
            } else if (unsaved) {
                text = e ? (e.large ? e.doc.allText() : e.text) : ""
            }
            out.tabs.push({ title: t.title, path: t.path, dirty: t.dirty, eol: t.eol, encoding: t.encoding,
                            text: text, stash: stash, cursor: e && !e.large ? e.area.cursorPosition : 0 })
        }
        backend.saveSession(JSON.stringify(out))
        backend.pruneStash(keep)
    }
    function restoreSession() {
        const raw = backend.loadSession()
        if (!raw) return false
        let s
        try { s = JSON.parse(raw) } catch (e) { return false }
        zoom = s.zoom || 1.0
        wrap = s.wrap !== false
        statusBar = s.statusBar !== false
        for (const t of (s.tabs || [])) {
            let text = t.text
            let uid = ""
            if (t.stash && backend.fileSize(backend.stashPath(t.stash)) > win.largeFile) {
                openLarge(t.path, t, t.stash)
                continue
            }
            if (t.stash) {
                const st = backend.readStash(t.stash)
                // the tab keeps the stash's name: the file is only written again after an edit, and a
                // new name would have it removed as unused at the next session save
                if (st.ok) { text = st.text; uid = t.stash }
            }
            if ((text === null || text === undefined) && t.path && backend.fileSize(t.path) > win.largeFile) {
                openLarge(t.path, t, "")
                continue
            }
            if ((text === null || text === undefined) && t.path && backend.fileSize(t.path) > win.bigFile) {
                openLater(t.path, t)
                continue
            }
            if (text === null || text === undefined) {
                const r = backend.readFile(t.path)
                if (!r.ok) continue
                text = r.text
            }
            if (!t.path && !text) continue
            newTab(t.title, t.path, text, t.eol, t.encoding, t.dirty, uid)
        }
        if (tabs.count) cur = Math.min(s.cur || 0, tabs.count - 1)
        return tabs.count > 0
    }

    onClosing: saveSession(true)
    // 주의(성능): 이걸 바꾸면 느려져요 — 고친 뒤 3초 있다가 한 번만 저장해요. 주기 타이머를 쓰면 가만히 있어도 CPU를 써요.
    // save a few seconds after the last edit (no periodic timer: idle CPU stays at 0) and when the app quits
    Timer { id: sessionSoon; interval: 3000; onTriggered: win.saveSession() }
    Connections { target: Qt.application; function onAboutToQuit() { win.saveSession(true) } }

    Component.onCompleted: {
        restoreSession()
        for (const f of startFiles) openPath(f)
        if (tabs.count === 0) newTab()
    }
    Connections {
        target: delayApp
        function onActivated(args) {
            if (args.length) { for (const a of args) win.openPath(a) } else win.newTab()
            win.raise(); win.requestActivate(); delayApp.raiseWindow()
        }
    }

    // ---------- layout ----------
    TTabStrip {
        id: strip
        x: 0; y: 0
        width: parent.width
        height: 36
        tabMaxWidth: 180
        model: tabs
        currentIndex: win.cur
        onActivated: (i) => { win.cur = i; Qt.callLater(() => win.ed && win.ed.focusEditor()) }
        onCloseRequested: (i) => win.closeTab(i, false)
        onAddRequested: win.newTab()
        onMoveRequested: (a, b) => { tabs.move(a, b, 1); if (win.cur === a) win.cur = b }
    }

    Item {
        id: menuRow
        y: strip.height
        width: parent.width
        height: 38
        Row {
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            TButton { id: fileBtn; variant: "ghost"; text: qsTr("파일"); implicitHeight: 28; font.weight: Font.Normal; onClicked: fileMenu.popup(fileBtn, 0, height + 2) }
            TButton { id: editBtn; variant: "ghost"; text: qsTr("편집"); implicitHeight: 28; font.weight: Font.Normal; onClicked: editMenu.popup(editBtn, 0, height + 2) }
            TButton { id: viewBtn; variant: "ghost"; text: qsTr("보기"); implicitHeight: 28; font.weight: Font.Normal; onClicked: viewMenu.popup(viewBtn, 0, height + 2) }
        }
        TIconButton {
            id: gear
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            box: 28
            iconName: "settings"
            tip: qsTr("설정")
            onClicked: settingsMenu.popup(gear, -200 + width, height + 2)
        }
    }

    Item {
        id: editors
        y: menuRow.y + menuRow.height
        width: parent.width
        height: parent.height - y - (win.statusBar ? status.height : 0)
        Repeater {
            id: edRep
            model: tabs
            delegate: Loader {
                id: slot
                required property int index
                required property var model
                anchors.fill: parent
                visible: index === win.cur
                // 주의(성능): 이걸 바꾸면 느려져요 — 큰 파일용 편집기는 큰 파일을 열 때만 불러와요.
                // LargeEditor.qml (and bigdoc.py behind it) is only loaded when a large file is opened;
                // newDoc() registers the QML type it imports
                Component.onCompleted: {
                    if (model.large) setSource("LargeEditor.qml", { doc: backend.newDoc() })
                    else sourceComponent = smallEd
                }
                onLoaded: if (model.large) {
                    item.zoom = Qt.binding(() => win.zoom)
                    item.wrap = Qt.binding(() => win.wrap)
                }
                Connections {
                    target: slot.model.large ? slot.item : null
                    function onEdited() {
                        slot.item.rev += 1
                        if (!slot.model.dirty) tabs.setProperty(slot.index, "dirty", true)
                        sessionSoon.restart()
                    }
                    function onZoomBy(d) { win.zoom = Math.max(0.5, Math.min(4, Math.round((win.zoom + d) * 10) / 10)) }
                    function onZoomReset() { win.zoom = 1.0 }
                    function onOpened(ok, error) {
                        const i = slot.index
                        tabs.setProperty(i, "pending", false)
                        if (!ok) { win.toast.show(qsTr("파일을 열 수 없어요: %1").arg(error), "x-circle"); win.closeTab(i, true); return }
                        if (!slot.item.fromStash) {     // a stash file is always UTF-8 with LF: the tab keeps what the session says
                            tabs.setProperty(i, "eol", slot.item.doc.eol)
                            tabs.setProperty(i, "encoding", slot.item.doc.encoding)
                        }
                        slot.item.fromStash = ""
                    }
                }
                Component {
                    id: smallEd
                    Editor {
                        id: edi
                        zoom: win.zoom
                        wrap: win.wrap
                        property bool loading: false
                        property int rev: 0                 // counts the edits (see saveSession)
                        property int stashedRev: 0
                        property double stashedAt: 0
                        Binding { target: edi.area; property: "readOnly"; value: true; when: slot.model.pending === true }
                        function load(t) { loading = true; text = t; loading = false; area.cursorPosition = 0 }
                        Component.onCompleted: { load(slot.model.initText); tabs.setProperty(slot.index, "initText", "") }
                        onEdited: if (!loading) { rev += 1; if (!slot.model.dirty) tabs.setProperty(slot.index, "dirty", true); sessionSoon.restart() }
                        onZoomBy: (d) => win.zoom = Math.max(0.5, Math.min(4, Math.round((win.zoom + d) * 10) / 10))
                        onZoomReset: win.zoom = 1.0
                    }
                }
            }
        }
    }

    FindBar {
        id: find
        editor: win.ed
        anchors.right: parent.right
        anchors.rightMargin: 14
        y: editors.y + 6
        z: 10
        onReplacedAll: (n) => win.toast.show(n > 0 ? qsTr("%1개를 바꿨어요.").arg(n) : (n === 0 ? qsTr("바꿀 내용이 없어요.") : qsTr("바꾸지 못했어요.")), n > 0 ? "check" : "x-circle")
    }

    // status bar: "줄 2, 열 9 | 44자 중 8자" ... "100% | Unix (LF) | UTF-8"
    Rectangle {
        id: status
        visible: win.statusBar
        anchors.bottom: parent.bottom
        width: parent.width
        height: 26
        color: Theme.windowBg
        Rectangle { width: parent.width; height: 1; color: Theme.divider }
        readonly property var lc: win.ed ? (win.ed.area.cursorPosition, win.ed.lineCol()) : ({ line: 1, col: 1 })
        readonly property int total: win.ed ? win.ed.area.length : 0
        readonly property bool large: !!win.ed && win.ed.large === true
        // (selectionEnd - selectionStart: the same number without copying the selected text at every change)
        readonly property int sel: win.ed ? (large ? win.ed.selLength : win.ed.area.selectionEnd - win.ed.area.selectionStart) : 0
        Row {
            x: 14
            height: parent.height
            StatusField { text: qsTr("줄 %1, 열 %2").arg(status.lc.line).arg(status.lc.col); minW: 110 }
            StatusField { text: status.sel > 0 ? qsTr("%1자 중 %2자").arg(status.total).arg(status.sel) : qsTr("%1자").arg(status.total); rule: status.large }
            // a large file: says so, and what works differently there (LargeEditor.qml `note`)
            StatusField { visible: status.large; text: status.large ? win.ed.note : ""; rule: false }
        }
        Row {
            anchors.right: parent.right
            anchors.rightMargin: 14
            height: parent.height
            layoutDirection: Qt.RightToLeft
            StatusField { text: tabs.count ? tabs.get(win.cur).encoding : "UTF-8"; rule: false; minW: 70 }
            StatusField { text: tabs.count ? ({ LF: "Unix (LF)", CRLF: "Windows (CRLF)", CR: "Macintosh (CR)" })[tabs.get(win.cur).eol] : "Unix (LF)"; minW: 110 }
            StatusField { text: Math.round(win.zoom * 100) + "%"; minW: 60 }
        }
    }
    component StatusField: Item {
        property alias text: t.text
        property bool rule: true
        property int minW: 0
        width: Math.max(minW, t.implicitWidth + 28)
        height: 26
        Text {
            id: t
            anchors.verticalCenter: parent.verticalCenter
            x: 0
            font.family: Theme.font
            font.pixelSize: Theme.fsSmall
            color: Theme.text2
        }
        Rectangle { visible: parent.rule; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; width: 1; height: 12; color: Theme.divider }
    }

    // ---------- menus ----------
    TMenu {
        id: fileMenu
        TMenuItem { text: qsTr("새 탭"); shortcut: "Ctrl+N"; iconName: "file-plus"; onTriggered: win.newTab() }
        TMenuItem { text: qsTr("열기…"); shortcut: "Ctrl+O"; iconName: "folder-open"; onTriggered: openDlg.open() }
        TMenuSeparator {}
        TMenuItem { text: qsTr("저장"); shortcut: "Ctrl+S"; iconName: "save"; onTriggered: win.save(win.cur) }
        TMenuItem { text: qsTr("다른 이름으로 저장…"); shortcut: "Ctrl+Shift+S"; onTriggered: win.saveAs(win.cur) }
        TMenuItem { text: qsTr("모두 저장"); shortcut: "Ctrl+Alt+S"; onTriggered: { for (let i = 0; i < tabs.count; ++i) if (tabs.get(i).dirty && tabs.get(i).path) win.save(i) } }
        TMenuSeparator {}
        TMenuItem { text: qsTr("탭 닫기"); shortcut: "Ctrl+W"; onTriggered: win.closeTab(win.cur, false) }
        TMenuItem { text: qsTr("창 닫기"); shortcut: "Ctrl+Shift+W"; onTriggered: win.close() }
    }
    TMenu {
        id: editMenu
        TMenuItem { text: qsTr("실행 취소"); shortcut: "Ctrl+Z"; iconName: "undo"; enabled: !!win.ed && win.ed.area.canUndo; onTriggered: win.ed.area.undo() }
        TMenuItem { text: qsTr("다시 실행"); shortcut: "Ctrl+Y"; iconName: "redo"; enabled: !!win.ed && win.ed.area.canRedo; onTriggered: win.ed.area.redo() }
        TMenuSeparator {}
        TMenuItem { text: qsTr("잘라내기"); shortcut: "Ctrl+X"; iconName: "scissors"; onTriggered: win.ed.area.cut() }
        TMenuItem { text: qsTr("복사"); shortcut: "Ctrl+C"; iconName: "copy"; onTriggered: win.ed.area.copy() }
        TMenuItem { text: qsTr("붙여넣기"); shortcut: "Ctrl+V"; iconName: "clipboard"; onTriggered: win.ed.area.paste() }
        TMenuSeparator {}
        TMenuItem { text: qsTr("찾기"); shortcut: "Ctrl+F"; iconName: "search"; onTriggered: find.open(false) }
        TMenuItem { text: qsTr("다음 찾기"); shortcut: "F3"; onTriggered: find.visible ? find.next() : find.open(false) }
        TMenuItem { text: qsTr("이전 찾기"); shortcut: "Shift+F3"; onTriggered: find.visible ? find.prev() : find.open(false) }
        TMenuItem { text: qsTr("찾기|바꾸기").split("|")[1]; shortcut: "Ctrl+H"; onTriggered: find.open(true) }
        TMenuItem { text: qsTr("줄 이동…"); shortcut: "Ctrl+G"; onTriggered: gotoDlg.ask() }
        TMenuSeparator {}
        TMenuItem { text: qsTr("모두 선택"); shortcut: "Ctrl+A"; onTriggered: win.ed.area.selectAll() }
        TMenuItem { text: qsTr("시간/날짜"); shortcut: "F5"; iconName: "clock"; onTriggered: win.insertTimeDate() }
    }
    TMenu {
        id: viewMenu
        TMenu {
            title: qsTr("확대/축소")
            TMenuItem { text: qsTr("확대"); shortcut: qsTr("Ctrl+더하기"); iconName: "zoom-in"; onTriggered: win.zoom = Math.min(4, win.zoom + 0.1) }
            TMenuItem { text: qsTr("축소"); shortcut: qsTr("Ctrl+빼기"); iconName: "zoom-out"; onTriggered: win.zoom = Math.max(0.5, win.zoom - 0.1) }
            TMenuItem { text: qsTr("기본 확대/축소 복원"); shortcut: "Ctrl+0"; onTriggered: win.zoom = 1.0 }
        }
        TMenuItem { text: qsTr("상태 표시줄"); checkable: true; checked: win.statusBar; onTriggered: win.statusBar = checked }
        TMenuItem { text: qsTr("자동 줄 바꿈"); checkable: true; checked: win.wrap; onTriggered: win.wrap = checked }
    }
    TMenu {
        id: settingsMenu
        TMenuItem { text: qsTr("자동 줄 바꿈"); checkable: true; checked: win.wrap; onTriggered: win.wrap = checked }
        TMenuItem { text: qsTr("상태 표시줄"); checkable: true; checked: win.statusBar; onTriggered: win.statusBar = checked }
        TMenuSeparator {}
        TMenu {
            title: qsTr("줄 끝 형식")
            TMenuItem { text: "Unix (LF)"; checkable: true; checked: tabs.count && tabs.get(win.cur).eol === "LF"; onTriggered: { tabs.setProperty(win.cur, "eol", "LF"); tabs.setProperty(win.cur, "dirty", true) } }
            TMenuItem { text: "Windows (CRLF)"; checkable: true; checked: tabs.count && tabs.get(win.cur).eol === "CRLF"; onTriggered: { tabs.setProperty(win.cur, "eol", "CRLF"); tabs.setProperty(win.cur, "dirty", true) } }
        }
        TMenu {
            title: qsTr("인코딩")
            TMenuItem { text: "UTF-8"; checkable: true; checked: tabs.count && tabs.get(win.cur).encoding === "UTF-8"; onTriggered: { tabs.setProperty(win.cur, "encoding", "UTF-8"); tabs.setProperty(win.cur, "dirty", true) } }
            TMenuItem { text: "UTF-8 BOM"; checkable: true; checked: tabs.count && tabs.get(win.cur).encoding === "UTF-8 BOM"; onTriggered: { tabs.setProperty(win.cur, "encoding", "UTF-8 BOM"); tabs.setProperty(win.cur, "dirty", true) } }
            TMenuItem { text: "ANSI (EUC-KR)"; checkable: true; checked: tabs.count && tabs.get(win.cur).encoding === "ANSI (EUC-KR)"; onTriggered: { tabs.setProperty(win.cur, "encoding", "ANSI (EUC-KR)"); tabs.setProperty(win.cur, "dirty", true) } }
        }
    }

    // ---------- shortcuts ----------
    Shortcut { sequences: [StandardKey.New, "Ctrl+T"]; onActivated: win.newTab() }
    Shortcut { sequences: [StandardKey.Open]; onActivated: openDlg.open() }
    Shortcut { sequences: [StandardKey.Save]; onActivated: win.save(win.cur) }
    Shortcut { sequence: "Ctrl+Shift+S"; onActivated: win.saveAs(win.cur) }
    Shortcut { sequence: "Ctrl+W"; onActivated: win.closeTab(win.cur, false) }
    Shortcut { sequence: "Ctrl+Shift+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+Tab"; onActivated: win.cur = (win.cur + 1) % tabs.count }
    Shortcut { sequence: "Ctrl+Shift+Tab"; onActivated: win.cur = (win.cur - 1 + tabs.count) % tabs.count }
    Shortcut { sequence: "F5"; onActivated: win.insertTimeDate() }
    Shortcut { sequences: [StandardKey.Find]; onActivated: find.open(false) }
    Shortcut { sequence: "Ctrl+H"; onActivated: find.open(true) }
    Shortcut { sequence: "F3"; onActivated: find.visible ? find.next() : find.open(false) }
    Shortcut { sequence: "Shift+F3"; onActivated: find.visible ? find.prev() : find.open(false) }
    Shortcut { sequence: "Escape"; enabled: find.visible; onActivated: find.close() }
    Shortcut { sequence: "Ctrl+Y"; onActivated: win.ed && win.ed.area.redo() }
    Shortcut { sequence: "Ctrl+G"; onActivated: gotoDlg.ask() }

    // ---------- dialogs ----------
    FileDialog {
        id: openDlg
        title: qsTr("열기")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("텍스트 문서 (*.txt)"), qsTr("모든 파일 (*)")]
        currentFolder: backend.documentsUrl()
        onAccepted: { for (const u of selectedFiles) win.openPath(backend.localPath(u.toString())) }
    }
    FileDialog {
        id: saveDlg
        property int tabIndex: 0
        property var then: null
        title: qsTr("다른 이름으로 저장")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("텍스트 문서 (*.txt)"), qsTr("모든 파일 (*)")]
        defaultSuffix: "txt"
        onAccepted: {
            const p = backend.localPath(selectedFile.toString())
            tabs.setProperty(tabIndex, "path", p)
            tabs.setProperty(tabIndex, "title", backend.baseName(p))
            win.save(tabIndex, then)
        }
    }
    TDialog {
        id: gotoDlg
        property int lines: 1
        title: qsTr("줄 이동")
        text: qsTr("이동할 줄 번호를 입력하세요. (1~%1)").arg(lines)
        buttons: [qsTr("이동"), qsTr("취소")]
        dialogWidth: 340
        function ask() {
            if (!win.ed || (tabs.count && tabs.get(win.cur).pending)) return
            lines = win.ed.large ? win.ed.doc.lineCount() : backend.lineCol(win.ed.area.textDocument, win.ed.area.length)[0]
            gotoField.text = String(win.ed.lineCol().line)
            open()
            gotoField.forceActiveFocus()
            gotoField.selectAll()
        }
        function go() {
            const n = Math.max(1, Math.min(lines, parseInt(gotoField.text) || 1))
            if (win.ed.large) win.ed.goToLine(n)
            else win.ed.area.cursorPosition = backend.linePos(win.ed.area.textDocument, n)
        }
        TField {
            id: gotoField
            width: parent.width
            inputMethodHints: Qt.ImhDigitsOnly
            validator: IntValidator { bottom: 1 }
            Keys.onReturnPressed: { gotoDlg.go(); gotoDlg.close(); win.ed.focusEditor() }
            Keys.onEnterPressed: { gotoDlg.go(); gotoDlg.close(); win.ed.focusEditor() }
        }
        onButtonClicked: (i) => { if (i === 0) go(); if (win.ed) win.ed.focusEditor() }
    }
    TDialog {
        id: askSave
        property int tabIndex: 0
        title: qsTr("메모장")
        buttons: [qsTr("저장"), qsTr("저장 안 함"), qsTr("취소")]
        onButtonClicked: (i) => {
            if (i === 0) {
                // a large file is written in a thread: by then the tab may have another number (another tab closed or moved)
                const uid = tabs.get(tabIndex).uid
                win.save(tabIndex, () => { for (let j = 0; j < tabs.count; ++j) if (tabs.get(j).uid === uid) { win.closeTab(j, true); break } })
            } else if (i === 1) win.closeTab(tabIndex, true)
            else if (win.ed) win.ed.focusEditor()
        }
    }
}
