// 하는 일: 프로세스 표예요. 머리글(합계, 정렬), 줄, 묶음 펼치기, 사용량에 따라 진해지는 칸, 선택, 키보드 조작이 여기 있어요.
// 부르는 곳: taskmanager/qml/ProcessesPage.qml 과 SimpleTablePage.qml (ProcTable { id: table }).
import QtQuick
import QtQuick.Templates as T
import DelayUI

// Process table (§9.5): header with totals over the labels ("1.9%" / "CPU"), 32 px rows, group headers,
// expandable groups, heat-tinted usage cells (accent 0–35 % alpha by value), selection = accent-soft.
Item {
    id: tbl
    property var columns: []          // [{ title, role, w (0 = fill), align: "left"|"right", heat: role, sort: key }]; keep it constant
    // 주의(성능): 이걸 바꾸면 느려져요 — columns 는 한 번 정하면 바꾸지 마세요. 1초마다 바뀌는 합계는 그래서 totals 에 따로 둬요
    // header totals by role, e.g. { cpu: "1.9%" }. Not part of `columns` on purpose: a new columns array
    // rebuilds every cell of every row (the per-row Repeater), and the totals change at every refresh.
    property var totals: ({})
    property alias model: list.model
    property string selectedKey: ""
    property string sortKey: ""
    signal activated(string key)
    signal contextMenu(string key, real x, real y)
    signal sortRequested(string key)

    readonly property real fixedW: columns.reduce((a, c) => a + (c.w || 0), 0)
    function colW(c) { return c.w ? c.w : Math.max(120, list.width - fixedW - 8) }

    // header
    Item {
        id: head
        width: parent.width
        height: 40
        Row {
            x: 0
            height: parent.height
            Repeater {
                model: tbl.columns
                delegate: Rectangle {
                    id: hc
                    required property var modelData
                    required property int index
                    readonly property string total: (modelData.role && tbl.totals[modelData.role]) || ""
                    width: tbl.colW(modelData)
                    height: head.height
                    color: hma.containsMouse ? Theme.hover : "transparent"
                    Rectangle { visible: hc.index > 0; width: 1; height: parent.height - 12; anchors.verticalCenter: parent.verticalCenter; color: Theme.divider }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: hc.modelData.align === "right" ? undefined : parent.left
                        anchors.right: hc.modelData.align === "right" ? parent.right : undefined
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        Text {
                            anchors.right: hc.modelData.align === "right" ? parent.right : undefined
                            visible: hc.total !== ""
                            text: hc.total
                            font.family: Theme.font; font.pixelSize: 13; font.weight: Font.DemiBold
                            color: Theme.text1
                        }
                        Row {
                            anchors.right: hc.modelData.align === "right" ? parent.right : undefined
                            spacing: 4
                            Text {
                                text: hc.modelData.title
                                font.family: Theme.font; font.pixelSize: 11
                                color: Theme.text2
                            }
                            TIcon {
                                visible: tbl.sortKey.split(" ")[0] === hc.modelData.sort
                                anchors.verticalCenter: parent.verticalCenter
                                name: tbl.sortKey.endsWith("desc") ? "chevron-down" : "chevron-up"
                                size: 10
                                color: Theme.text2
                            }
                        }
                    }
                    MouseArea { id: hma; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, hma); anchors.fill: parent; hoverEnabled: true; enabled: !!hc.modelData.sort; onClicked: tbl.sortRequested(hc.modelData.sort) }
                }
            }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.divider }
    }

    ListView {
        id: list
        anchors.top: head.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        // 주의(성능): 이걸 바꾸면 느려져요 — reuseItems 는 화면 밖으로 나간 줄을 다시 써요. 끄면 스크롤할 때마다 줄을 새로 만들어요
        reuseItems: true
        cacheBuffer: 96
        T.ScrollBar.vertical: TScrollBar {}
        // a process that starts fades in where it belongs and the rows under it slide down to make room;
        // one that ends leaves at once and the rows close up (opacity and row position only). The new row is
        // readable in its first frame (35 %, as SListIn / SAppear), not blank
        add: Transition { enabled: Theme.motion > 0; NumberAnimation { property: "opacity"; from: 0.35; to: 1; duration: Theme.listMs; easing.type: Easing.OutCubic } }
        displaced: Transition { enabled: Theme.motion > 0; NumberAnimation { property: "y"; duration: Theme.listMs; easing.type: Easing.OutCubic } }

        delegate: Item {
            id: row
            required property int index
            required property string key
            required property string kind
            required property int depth
            required property string name
            required property string icon
            required property bool expanded
            required property var model
            readonly property bool isHeader: kind === "header"
            readonly property bool sel: tbl.selectedKey === key
            width: ListView.view.width
            height: isHeader ? 34 : 32
            ListView.onReused: opacity = 1        // pooled in the middle of its fade-in

            Rectangle {
                anchors.fill: parent
                anchors.leftMargin: 4
                anchors.rightMargin: 4
                radius: Theme.rXs
                visible: !row.isHeader
                color: row.sel ? Theme.accentSoft : rma.containsMouse ? Theme.hover : "transparent"
            }

            // header ("앱 (5)")
            Text {
                visible: row.isHeader
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: 3
                text: row.name
                font.family: Theme.font; font.pixelSize: 13; font.weight: Font.DemiBold
                color: Theme.text1
            }

            // 주의(성능): 이걸 바꾸면 느려져요 — 칸 일곱 개를 직접 적어 뒀어요. Repeater 로 바꾸면 줄마다 물건이 세 배로 늘어 스크롤·페이지 전환이 느려져요
            // Usage cells: a fixed row of cells (a table has eight columns at most), not a Repeater per row.
            // A Repeater brings a delegate model of its own for every row, and the name column used to be
            // built inside every cell and hidden in all but the first; a row is now a third of the objects,
            // which is what a page switch and fast scrolling pay for.
            Row {
                visible: !row.isHeader
                height: parent.height
                Item { width: nameRow.colWidth; height: 1 }          // the name column, drawn below
                ProcCell { col: tbl.columns[1] || null; rowModel: row.model; width: col ? tbl.colW(col) : 0 }
                ProcCell { col: tbl.columns[2] || null; rowModel: row.model; width: col ? tbl.colW(col) : 0 }
                ProcCell { col: tbl.columns[3] || null; rowModel: row.model; width: col ? tbl.colW(col) : 0 }
                ProcCell { col: tbl.columns[4] || null; rowModel: row.model; width: col ? tbl.colW(col) : 0 }
                ProcCell { col: tbl.columns[5] || null; rowModel: row.model; width: col ? tbl.colW(col) : 0 }
                ProcCell { col: tbl.columns[6] || null; rowModel: row.model; width: col ? tbl.colW(col) : 0 }
                ProcCell { col: tbl.columns[7] || null; rowModel: row.model; width: col ? tbl.colW(col) : 0 }
            }
            Row {                         // name column: chevron, icon, name
                id: nameRow
                readonly property real colWidth: tbl.columns.length > 0 ? tbl.colW(tbl.columns[0]) : 0
                visible: !row.isHeader
                x: 6 + row.depth * 22
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Item {
                    width: 16; height: 16
                    anchors.verticalCenter: parent.verticalCenter
                    TIcon {
                        anchors.centerIn: parent
                        visible: row.kind === "group"
                        name: row.kind === "group" ? (row.expanded ? "chevron-down" : "chevron-right") : ""
                        size: 12
                        color: Theme.text2
                    }
                    MouseArea { anchors.fill: parent; enabled: row.kind === "group"; onClicked: backend.toggle(row.key) }
                }
                Image {
                    visible: row.icon !== ""
                    width: 16; height: 16
                    anchors.verticalCenter: parent.verticalCenter
                    source: row.icon !== "" ? (iconResolver.rev, iconResolver.url(row.icon)) : ""     // file:// (no Python image provider: deadlock)
                    sourceSize: Qt.size(32, 32)
                    asynchronous: true
                    cache: true
                }
                TIcon {
                    visible: row.icon === ""
                    anchors.verticalCenter: parent.verticalCenter
                    name: row.icon === "" ? "window" : ""
                    size: 15
                    color: Theme.text2
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: nameRow.colWidth - 60 - row.depth * 22
                    text: row.name
                    font.family: Theme.font; font.pixelSize: 13
                    color: Theme.text1
                    elide: Text.ElideRight
                }
            }
            MouseArea {
                id: rma
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                z: -1
                onClicked: (m) => {
                    if (row.isHeader) { backend.toggle(row.key); return }
                    tbl.selectedKey = row.key
                    tbl.selIndex = row.index
                    tbl.forceActiveFocus()          // ↑ ↓ / Delete then act on the table
                    if (m.button === Qt.RightButton) tbl.contextMenu(row.key, m.x, m.y)
                }
                onDoubleClicked: if (row.kind === "group") backend.toggle(row.key); else tbl.activated(row.key)
            }
        }
    }

    // keyboard: the table is a Tab stop (ring around it); ↑ ↓ Page Up/Down Home End move the selection,
    // Enter opens a group / the details, ← → collapse / expand a group, the Menu key opens the row's menu,
    // Delete ends the task
    activeFocusOnTab: true
    property int selIndex: -1
    // the page gives the table the focus when it opens: the ring shows only once the keyboard is used
    // (reached with Tab / Shift+Tab, or a key handled here)
    onActiveFocusChanged: Theme.focusRing(tbl, activeFocus && (tbl.focusReason === Qt.TabFocusReason || tbl.focusReason === Qt.BacktabFocusReason))   // (Item.focusReason: Qt 6.7+; undefined before)
    readonly property real focusRadius: Theme.rSm
    function selectAt(i, d) {
        const n = list.count
        if (n === 0) return
        i = Math.max(0, Math.min(n - 1, i))
        for (let k = 0; k < n; k++) {             // skip the section headers ("앱 (5)") in the direction of travel
            list.positionViewAtIndex(i, ListView.Contain)
            const it = list.itemAtIndex(i)
            if (it && !it.isHeader) { tbl.selIndex = i; tbl.selectedKey = it.key; return }
            const j = i + (d || 1)
            if (j < 0 || j >= n) return
            i = j
        }
    }
    // 어려운 부분: 목록이 1초마다 바뀌어서 줄 번호(selIndex)는 믿을 수 없어요. 키를 누를 때마다 키 값(selectedKey)으로 줄을 다시 찾아요
    // selIndex is where the selected row was when it was picked. The list refreshes every second, and sorted
    // by CPU or memory the rows trade places: the highlight follows the key, but the remembered index then
    // pointed at another process (Enter opened that one's details, ← → folded another group, ↑ ↓ started
    // from the wrong place). Looked up again before every key.
    function syncSel() {
        if (selectedKey === "" || !list.model || !list.model.indexOfKey) return
        const i = list.model.indexOfKey(selectedKey)
        if (i >= 0) selIndex = i
        else { selectedKey = ""; selIndex = Math.min(selIndex, list.count - 1) }      // the process has ended
    }
    function current() {
        if (selIndex < 0) return null
        list.positionViewAtIndex(selIndex, ListView.Contain)      // scrolled away with the wheel: no item otherwise
        return list.itemAtIndex(selIndex)
    }
    Keys.onPressed: (e) => {
        tbl.syncSel()
        const k = e.key, page = Math.max(1, Math.floor(list.height / 32) - 1), it = tbl.current()
        if (k === Qt.Key_Delete && tbl.selectedKey) backend.endTask(tbl.selectedKey)
        else if (k === Qt.Key_Down || k === Qt.Key_Up) tbl.selectAt(tbl.selIndex + (k === Qt.Key_Down ? 1 : -1), k === Qt.Key_Down ? 1 : -1)
        else if (k === Qt.Key_PageDown || k === Qt.Key_PageUp) tbl.selectAt(tbl.selIndex + (k === Qt.Key_PageDown ? page : -page), k === Qt.Key_PageDown ? 1 : -1)
        else if (k === Qt.Key_Home || k === Qt.Key_End) tbl.selectAt(k === Qt.Key_Home ? 0 : list.count - 1, k === Qt.Key_Home ? 1 : -1)
        else if ((k === Qt.Key_Return || k === Qt.Key_Enter) && it) { if (it.kind === "group") backend.toggle(it.key); else tbl.activated(it.key) }
        else if ((k === Qt.Key_Left || k === Qt.Key_Right) && it && it.kind === "group") { if (it.expanded !== (k === Qt.Key_Right)) backend.toggle(it.key) }
        else if ((k === Qt.Key_Menu || (k === Qt.Key_F10 && (e.modifiers & Qt.ShiftModifier))) && it) { const p = it.mapToItem(tbl, 40, it.height); tbl.contextMenu(it.key, p.x, p.y) }
        else return
        e.accepted = true
        Theme.focusRing(tbl, true)
    }
}
