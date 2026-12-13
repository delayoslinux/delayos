// 하는 일: 단축키 바꾸기 페이지예요. 전역 단축키를 묶음별로 보여 주고, 새 키를 눌러서 바꾸거나 끄고, 기본값으로 되돌려요.
// 명령 단축키(이름 + 명령 + 키)도 여기서 넣고 빼요. 바꾼 키는 로그아웃 없이 바로 적용돼요 (sb/keys.py → kglobalaccel).
// (12-11: KDE의 단축키 창(kcm_keys) 대신)
// 부르는 곳: 키보드 단축키 페이지의 "단축키 바꾸기" (registry.js의 shortcutedit).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

SPage {
    id: pg
    property var acts: []            // every action: { id, c, a, n, s, g, gn, d, ds, has, cmd, x } (does not change with the keys)
    property var cur: ({})           // id -> { k: [Qt key ints], ks: [names], relogin } (changes here without rebuilding the rows)
    property var groupIds: []        // [{ g, gn }] in page order
    property bool loaded: false
    property bool failed: false
    property string q: ""
    property string openG: ""        // the group that is unfolded
    property bool showAll: false     // also the actions that have no key and no default key
    property bool busy: false
    readonly property int maxShown: 60
    readonly property var noKeys: ({ k: [], ks: [], relogin: false })

    // recording a key (capDlg)
    property var edit: null          // the action being changed
    property int capCode: 0          // recorded key (Qt key | modifiers), 0 = nothing yet
    property int capMods: 0          // modifiers held right now
    property string capText: ""      // name of capCode from the backend
    property bool capNone: false     // Backspace: no key
    property bool keepOld: false     // add the new key next to the ones the action has
    property string capHint: ""
    property int blockSeq: 0
    readonly property var capOwner: capCode && edit ? owner(capCode, edit.id) : null
    // reset of one action whose default key another action holds (stealDlg), command to remove (rmDlg)
    property var pend: null
    property var rmItem: null

    readonly property var groupNames: ({
        delayos: qsTr("DelayOS 앱 및 기능"), kwin: qsTr("창 및 데스크톱"), plasmashell: qsTr("시작, 작업 표시줄, 바탕 화면"),
        capture: qsTr("화면 캡처 및 녹화 (Spectacle)"), kmix: qsTr("소리"), mediacontrol: qsTr("미디어 재생"),
        ksmserver: qsTr("잠금 및 로그아웃"), power: qsTr("전원 및 밝기"), kbd: qsTr("키보드 레이아웃"),
        access: qsTr("접근성"), apps: qsTr("앱 실행"), custom: qsTr("명령 단축키")
    })
    function groupName(g, gn) { return groupNames[g] || gn || g }

    function refresh() {
        win.call("sb.keys.list_all", [], function(r) {
            pg.loaded = true
            if (!r || r.error || r.ok !== true) { pg.failed = true; return }
            pg.failed = false
            pg.cur = r.cur; pg.groupIds = r.groups; pg.acts = r.items
        })
    }
    // Meta is the Windows key on this page, as on the 키보드 단축키 page
    function winName(s) { return s.replace(/Meta/g, "Win") }
    function keysText(names) { return names.length ? names.map(winName).join(", ") : qsTr("없음") }
    function sameKeys(a, b) {
        if (a.length !== b.length) return false
        for (var i = 0; i < a.length; i++) if (b.indexOf(a[i]) < 0) return false
        return true
    }
    // the other action that has this key now
    function owner(code, exceptId) {
        for (var i = 0; i < acts.length; i++) {
            if (acts[i].id === exceptId) continue
            var c = cur[acts[i].id]
            if (c && c.k.indexOf(code) >= 0) return acts[i]
        }
        return null
    }
    function merge(r) {
        if (!r || !r.changed || !r.changed.length) return
        var c = Object.assign({}, pg.cur)
        r.changed.forEach(function(e) { c[e.id] = { k: e.k, ks: e.ks, relogin: e.relogin } })
        pg.cur = c
    }
    function rowsOf(g) {
        var all = pg.showAll
        return acts.filter(function(it) { return it.g === g && (all || it.has) })
    }
    function countOf(g) { var n = 0; for (var i = 0; i < acts.length; i++) if (acts[i].g === g) n++; return n }
    function hiddenOf(g) { var n = 0; for (var i = 0; i < acts.length; i++) if (acts[i].g === g && !acts[i].has) n++; return n }
    readonly property var customActs: acts.filter(function(it) { return it.cmd })

    // search: name, original (English) name, component and the keys; at most maxShown rows are built
    function match(it, f) {
        if (it.n.toLowerCase().indexOf(f) >= 0 || it.s.toLowerCase().indexOf(f) >= 0) return true
        var c = cur[it.id]
        return !!c && c.ks.some(function(k) { return k.toLowerCase().indexOf(f) >= 0 || winName(k).toLowerCase().indexOf(f) >= 0 })
    }
    readonly property var foundAll: {
        var f = q.trim().toLowerCase(), r = []
        if (!f) return r
        for (var i = 0; i < acts.length; i++) if (match(acts[i], f)) r.push(acts[i])
        return r
    }
    readonly property var found: foundAll.slice(0, maxShown)
    Timer { id: qTimer; interval: 150; onTriggered: pg.q = field.query }

    // ---- changing keys ----
    function apply(it, keys, steal) {
        pg.busy = true
        win.call("sb.keys.set_keys", [it.c, it.a, keys, !!steal], function(r) {
            pg.busy = false
            pg.merge(r)
            if (!r || r.ok !== true) {
                win.toast(r && r.conflict ? qsTr("이 키는 이미 '%1'에 쓰이고 있습니다").arg(r.conflict)
                                          : qsTr("단축키를 바꾸지 못했습니다"), "g:cross")
                return
            }
            win.toast(r.relogin ? qsTr("저장했습니다. 다시 로그인하면 적용됩니다") : qsTr("단축키를 바꿨습니다"), "g:check")
        })
    }
    function resetOne(it) {
        var o = null
        for (var i = 0; i < it.d.length && !o; i++) o = owner(it.d[i], it.id)
        if (o) { pg.pend = { it: it, other: o }; stealDlg.open() }
        else apply(it, it.d, false)
    }
    function resetAll() {
        pg.busy = true
        win.call("sb.keys.reset_all", [], function(r) {
            pg.busy = false
            pg.merge(r)
            if (!r || r.error) { win.toast(qsTr("단축키를 되돌리지 못했습니다"), "g:cross"); return }
            if (r.ok !== true) win.toast(qsTr("일부 단축키는 되돌리지 못했습니다"), "g:cross")
            else win.toast(r.relogin ? qsTr("기본값으로 되돌렸습니다. 다시 로그인하면 적용됩니다") : qsTr("모든 단축키를 기본값으로 되돌렸습니다"), "g:check")
        })
    }

    // ---- recording ----
    // global shortcuts are off while the dialog is open: else Win+E would open Files instead of being recorded
    function blockKeys(on) { pg.blockSeq++; win.call("sb.keys.block", [on, pg.blockSeq]) }
    Component.onDestruction: win.call("sb.keys.block", [false, pg.blockSeq + 1])
    function startEdit(it) {
        pg.edit = it
        pg.capCode = 0; pg.capMods = 0; pg.capText = ""; pg.capNone = false; pg.keepOld = false; pg.capHint = ""
        capDlg.open()
        capBox.forceActiveFocus()
    }
    function modsText(m) {
        var p = []
        if (m & Qt.MetaModifier) p.push("Win")
        if (m & Qt.ControlModifier) p.push("Ctrl")
        if (m & Qt.AltModifier) p.push("Alt")
        if (m & Qt.ShiftModifier) p.push("Shift")
        return p.join("+")
    }
    function isModKey(k) {
        return k === Qt.Key_Shift || k === Qt.Key_Control || k === Qt.Key_Meta || k === Qt.Key_Alt || k === Qt.Key_AltGr
            || k === Qt.Key_Super_L || k === Qt.Key_Super_R || k === Qt.Key_Hyper_L || k === Qt.Key_Hyper_R
            || k === Qt.Key_CapsLock || k === Qt.Key_NumLock || k === Qt.Key_ScrollLock
    }
    // one key press in the record box; false = not ours (plain Tab moves the focus on)
    function capKey(e) {
        var mask = Qt.ShiftModifier | Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier
        var m = e.modifiers & mask, k = e.key
        capTimer.restart()
        if (e.isAutoRepeat) return true
        if (k === 0 || k === Qt.Key_unknown || isModKey(k)) { pg.capMods = m; return true }
        if (!m) {
            if (k === Qt.Key_Escape) { capDlg.close(); capDlg.rejected(); return true }
            if (k === Qt.Key_Backspace) { pg.capNone = true; pg.capCode = 0; pg.capText = ""; pg.capHint = ""; return true }
            if (k === Qt.Key_Return || k === Qt.Key_Enter) { pg.saveCap(); return true }
            if (k === Qt.Key_Tab) return false
        }
        if (k === Qt.Key_Backtab) {
            if (m === Qt.ShiftModifier) return false
            k = Qt.Key_Tab; m |= Qt.ShiftModifier                    // Alt+Shift+Tab, as kglobalaccel stores it
        }
        if (k < 0x01000000) {
            // a letter, digit or symbol needs Ctrl, Alt or Win (else typing would trigger it)
            if (!(m & ~Qt.ShiftModifier)) {
                pg.capHint = qsTr("문자 키는 Ctrl, Alt 또는 Win 키와 함께 누르세요")
                pg.capMods = m
                return true
            }
            // a symbol typed with Shift ("!" on Shift+1) is stored without Shift, as KDE does; letters keep it
            if ((m & Qt.ShiftModifier) && !(k >= Qt.Key_A && k <= Qt.Key_Z)) m &= ~Qt.ShiftModifier
        }
        var code = k | m
        pg.capNone = false; pg.capHint = ""; pg.capMods = m; pg.capText = ""; pg.capCode = code
        win.call("sb.keys.name_of", [code], function(r) {
            if (pg.capCode !== code) return
            if (!r || !r.s) { pg.capCode = 0; pg.capHint = qsTr("이 키는 단축키로 쓸 수 없습니다") }
            else pg.capText = r.s
        })
        return true
    }
    function saveCap() {
        var it = pg.edit
        if (!it || pg.busy) return
        var keys = []
        if (!pg.capNone) {
            if (!pg.capCode || !pg.capText) { pg.capHint = qsTr("먼저 새 키 조합을 누르세요"); return }
            if (pg.keepOld) keys = (pg.cur[it.id] || pg.noKeys).k.slice()
            if (keys.indexOf(pg.capCode) < 0) keys.push(pg.capCode)
        }
        var steal = pg.capOwner !== null
        capDlg.close()
        pg.apply(it, keys, steal)
    }

    // ---- page ----
    SRow {
        icon: "configure-shortcuts"; title: qsTr("단축키 바꾸기")
        subtitle: qsTr("동작을 골라 새 키를 누르면 바로 적용됩니다. Win은 키보드의 Windows 키입니다.")
        SButton { text: qsTr("모두 기본값으로"); enabled: pg.loaded && !pg.failed && !pg.busy; onClicked: resetAllDlg.open() }
    }
    SField {
        id: field
        Layout.topMargin: 8; Layout.bottomMargin: 8
        implicitWidth: 320
        placeholder: qsTr("동작 또는 키 검색 (예: 최대화, Win+E)")
        onQueryChanged: qTimer.restart()
    }
    SText { visible: !pg.loaded; text: qsTr("단축키를 불러오는 중…"); role: "sub" }
    SText {
        visible: pg.loaded && pg.failed; role: "sub"; Layout.fillWidth: true; wrapMode: Text.Wrap
        text: qsTr("단축키 목록을 불러오지 못했습니다. 다시 로그인한 뒤 열어 보세요.")
    }

    // one action: name, keys, 기본값 (when changed), 바꾸기, 제거 (command shortcuts)
    Component {
        id: actRow
        SRow {
            id: ar
            required property var modelData
            readonly property var act: modelData
            readonly property var now: pg.cur[act.id] || pg.noKeys
            readonly property bool isChanged: !act.cmd && !pg.sameKeys(now.k, act.d)
            title: act.n
            subtitle: {
                var p = []
                if (pg.q.trim() && !act.cmd) p.push(pg.groupName(act.g, act.gn))
                if (act.cmd) p.push(act.x)
                if (isChanged) p.push(qsTr("기본값: %1").arg(pg.keysText(act.ds)))
                if (now.relogin) p.push(qsTr("다시 로그인하면 적용됩니다"))
                return p.join("  ·  ")
            }
            Row {
                spacing: 8
                SText {
                    anchors.verticalCenter: parent.verticalCenter
                    text: pg.keysText(ar.now.ks)
                    role: ar.now.ks.length ? "body" : "muted"
                    font.pixelSize: 13
                }
                SButton { visible: ar.isChanged; enabled: !pg.busy; text: qsTr("기본값"); onClicked: pg.resetOne(ar.act) }
                SButton { enabled: !pg.busy; text: qsTr("바꾸기"); onClicked: pg.startEdit(ar.act) }
                SButton { visible: ar.act.cmd; enabled: !pg.busy; text: qsTr("제거"); onClicked: { pg.rmItem = ar.act; rmDlg.open() } }
            }
        }
    }

    // search results
    Repeater { model: pg.q.trim() ? pg.found : []; delegate: actRow }
    SText {
        visible: pg.loaded && !pg.failed && !!pg.q.trim() && !pg.found.length
        text: qsTr("찾는 단축키가 없습니다."); role: "sub"
    }
    SText {
        visible: pg.foundAll.length > pg.found.length
        text: qsTr("%1개 중 %2개만 표시합니다. 더 자세히 입력하세요.").arg(pg.foundAll.length).arg(pg.found.length); role: "sub"
    }

    // command shortcuts
    SHeader { visible: pg.loaded && !pg.failed && !pg.q.trim(); text: qsTr("명령 단축키") }
    Repeater { model: pg.q.trim() ? [] : pg.customActs; delegate: actRow }
    SRow {
        visible: pg.loaded && !pg.failed && !pg.q.trim()
        icon: "list-add"; title: qsTr("명령 단축키 추가"); subtitle: qsTr("키를 누르면 실행할 프로그램이나 명령을 정합니다")
        SButton { text: qsTr("추가"); enabled: !pg.busy; onClicked: { nameField.text = ""; cmdField.text = ""; addDlg.open(); nameField.input.forceActiveFocus() } }
    }

    // the groups: one row each, the open one shows its actions under it
    SHeader { visible: pg.loaded && !pg.failed && !pg.q.trim(); text: qsTr("동작") }
    Repeater {
        model: pg.q.trim() ? [] : pg.groupIds
        ColumnLayout {
            id: grp
            required property var modelData
            readonly property string gid: modelData.g
            readonly property bool isOpen: pg.openG === gid
            Layout.fillWidth: true
            spacing: 4
            SRow {
                icon: "input-keyboard"
                title: pg.groupName(grp.gid, grp.modelData.gn)
                subtitle: qsTr("동작 %1개").arg(pg.countOf(grp.gid))
                clickable: true
                onClicked: { pg.showAll = false; pg.openG = grp.isOpen ? "" : grp.gid }
                SIcon { name: Qt.resolvedUrl(grp.isOpen ? "../glyphs/chevron-up.svg" : "../glyphs/chevron-down.svg"); size: 12; tint: Theme.text2 }
            }
            Repeater { model: grp.isOpen ? pg.rowsOf(grp.gid) : []; delegate: actRow }
            SRow {
                visible: grp.isOpen && !pg.showAll && pg.hiddenOf(grp.gid) > 0
                title: qsTr("키가 없는 동작 %1개 더 보기").arg(pg.hiddenOf(grp.gid))
                clickable: true
                onClicked: pg.showAll = true
            }
        }
    }

    // ---- dialogs ----
    // record a key: the box has the keyboard; Esc cancels, Backspace = no key, Enter saves
    SDialog {
        id: capDlg; parent: pg
        cardWidth: 440
        title: pg.edit ? pg.edit.n : ""
        text: qsTr("새 키 조합을 누르세요. Esc: 취소, Backspace: 키 없음")
        acceptText: pg.capOwner ? qsTr("바꾸기") : qsTr("저장")
        onOpenedChanged: pg.blockKeys(opened)
        onAccepted: pg.saveCap()
        // nobody is pressing keys: do not leave the global shortcuts off
        Timer { id: capTimer; interval: 30000; running: capDlg.opened; onTriggered: { capDlg.close(); capDlg.rejected() } }
        Rectangle {
            id: capBox
            Layout.fillWidth: true
            implicitHeight: 64
            radius: Theme.rMd
            color: Theme.field
            border.width: 1
            border.color: activeFocus ? Theme.accent : (Theme.dark ? Qt.rgba(1, 1, 1, 0.10) : Theme.fieldBorder)
            activeFocusOnTab: true
            Keys.onShortcutOverride: (e) => { e.accepted = true }
            Keys.onPressed: (e) => { e.accepted = pg.capKey(e) }
            Keys.onReleased: (e) => {
                if (!pg.capCode) pg.capMods = e.modifiers & (Qt.ShiftModifier | Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)
                e.accepted = true
            }
            MouseArea { anchors.fill: parent; onClicked: capBox.forceActiveFocus() }
            SText {
                anchors.centerIn: parent
                font.pixelSize: 17; font.weight: Font.DemiBold
                role: pg.capNone || pg.capCode ? "body" : "muted"
                text: pg.capNone ? qsTr("키 없음")
                    : pg.capCode ? (pg.capText ? pg.winName(pg.capText) : "…")
                    : pg.capMods ? pg.modsText(pg.capMods) + "+…"
                    : capBox.activeFocus ? qsTr("키를 누르세요") : qsTr("여기를 눌러 키 입력")
            }
        }
        SText {
            Layout.fillWidth: true; wrapMode: Text.Wrap; role: "sub"
            text: qsTr("현재 키: %1").arg(pg.edit ? pg.keysText((pg.cur[pg.edit.id] || pg.noKeys).ks) : "")
        }
        SText {
            visible: pg.capOwner !== null
            Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.danger; font.pixelSize: 13
            text: pg.capOwner ? qsTr("이 키는 이미 '%1' (%2)에 쓰이고 있습니다. 바꾸면 그 동작에서 이 키가 빠집니다.")
                                    .arg(pg.capOwner.n).arg(pg.groupName(pg.capOwner.g, pg.capOwner.gn)) : ""
        }
        SText {
            visible: pg.capHint !== "" && pg.capOwner === null
            Layout.fillWidth: true; wrapMode: Text.Wrap; role: "sub"
            text: pg.capHint
        }
        RowLayout {
            visible: !!pg.edit && (pg.cur[pg.edit.id] || pg.noKeys).k.length > 0 && !pg.capNone
            Layout.fillWidth: true
            spacing: 8
            SText { Layout.fillWidth: true; text: qsTr("지금 키는 그대로 두고 새 키 추가") }
            SToggle { checked: pg.keepOld; showLabel: false; onToggled: (on) => { pg.keepOld = on; capBox.forceActiveFocus() } }
        }
    }

    // a default key that another action holds
    SDialog {
        id: stealDlg; parent: pg
        title: qsTr("단축키 충돌")
        text: pg.pend ? qsTr("'%1'의 기본 키는 이미 '%2'에 쓰이고 있습니다. 바꾸면 '%2'에서 그 키가 빠집니다.")
                            .arg(pg.pend.it.n).arg(pg.pend.other.n) : ""
        acceptText: qsTr("바꾸기")
        onAccepted: { var p = pg.pend; stealDlg.close(); if (p) pg.apply(p.it, p.it.d, true) }
    }

    SDialog {
        id: resetAllDlg; parent: pg
        title: qsTr("모두 기본값으로")
        text: qsTr("바꾼 단축키를 모두 DelayOS 기본값으로 되돌립니다. 명령 단축키는 그대로 둡니다.")
        acceptText: qsTr("되돌리기")
        onAccepted: { resetAllDlg.close(); pg.resetAll() }
    }

    // new command shortcut: name and command here, the key in the record dialog right after
    SDialog {
        id: addDlg; parent: pg
        cardWidth: 440
        title: qsTr("명령 단축키 추가")
        text: qsTr("이름과 실행할 명령을 입력하세요. 다음 단계에서 키를 누릅니다.")
        acceptText: qsTr("다음")
        SField { id: nameField; search: false; placeholder: qsTr("이름 (예: 계산기)"); Layout.fillWidth: true; implicitHeight: 34; onAccepted: cmdField.input.forceActiveFocus() }
        SField { id: cmdField; search: false; placeholder: qsTr("명령 (예: kcalc)"); Layout.fillWidth: true; implicitHeight: 34; onAccepted: addDlg.accepted() }
        onAccepted: {
            var n = nameField.text.trim(), c = cmdField.text.trim()
            if (!n || !c || busy) return
            busy = true
            win.call("sb.keys.add_command", [n, c], function(r) {
                addDlg.busy = false
                if (!r || r.ok !== true) { win.toast(qsTr("명령 단축키를 추가하지 못했습니다"), "g:cross"); return }
                addDlg.close()
                pg.merge(r)
                pg.acts = pg.acts.concat([r.item])
                pg.startEdit(r.item)
            })
        }
    }

    SDialog {
        id: rmDlg; parent: pg
        title: pg.rmItem ? qsTr("%1 제거").arg(pg.rmItem.n) : ""
        text: qsTr("이 명령 단축키를 제거합니다.")
        acceptText: qsTr("제거"); acceptKind: "danger"
        onAccepted: {
            var it = pg.rmItem; rmDlg.close()
            if (!it) return
            pg.busy = true
            win.call("sb.keys.remove_command", [it.c], function(r) {
                pg.busy = false
                if (!r || r.ok !== true) { win.toast(qsTr("명령 단축키를 제거하지 못했습니다"), "g:cross"); return }
                pg.acts = pg.acts.filter(function(e) { return e.id !== it.id })
                win.toast(qsTr("명령 단축키를 제거했습니다"), "g:check")
            })
        }
    }
}
