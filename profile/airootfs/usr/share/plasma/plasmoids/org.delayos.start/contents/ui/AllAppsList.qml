// 하는 일: 시작 메뉴 안의 "모든 앱" 목록이에요 (글자 머리말 #, A-Z, ㄱ-ㅎ 과 글자 점프 격자).
// 부르는 곳: plasmoids/org.delayos.start/contents/ui/StartPanel.qml 의 Loader (모든 앱을 처음 누를 때 만들어요).
import QtQuick
import QtQuick.Templates as T
import org.kde.kirigami as Kirigami
import org.kde.plasma.private.kicker as Kicker
import DelayUI

// Start's "모든 앱" list (Windows 11 style): every app, one row each (icon + name), under letter headers
// '#', A-Z, then ㄱ ㄴ ㄷ ... ㅎ. Built by StartPanel's Loader the first time 모든 앱 is opened (Start itself
// opens without it); afterwards only checked again when 모든 앱 is opened, and rebuilt only when the
// app list changed (install / removal / rename).
// Same source as the full-screen org.delayos.allapps grid: kicker RootModel row 0, which already leaves out
// NoDisplay / hidden entries.
// A click on a letter header shows the letter grid; a letter there jumps to its group.
Item {
    id: root
    property var host: null                 // the StartPanel: close(), typeAhead(e), focusSearch(), tabOut(fwd)
    property var applet: null               // the PlasmoidItem (RootModel.appletInterface, as in allapps)
    property bool jumping: false            // the letter grid is shown instead of the list

    // ---------------------------------------------------------------- model
    Kicker.RootModel {
        id: rootModel
        autoPopulate: false
        appletInterface: root.applet
        flat: true
        sorted: true
        showSeparators: false
        appNameFormat: 0          // name only
        showAllApps: true
        showAllAppsCategorized: false
        showRecentApps: false
        showRecentDocs: false
        showPowerSession: false
        showFavoritesPlaceholder: false
    }
    property var apps: null
    property var _names: []                  // display names by source row at the last build
    // '#', A..Z, then the 14 basic Korean initials: the group order of the list and the cells of the letter grid
    readonly property var groups: {
        let g = ["#"]
        for (let i = 0; i < 26; i++) g.push(String.fromCharCode(65 + i))
        return g.concat("ㄱㄴㄷㄹㅁㅂㅅㅇㅈㅊㅋㅌㅍㅎ".split(""))
    }
    property var firstRow: ({})              // group letter -> first list index

    // initial consonant of a syllable (19 initials), double consonants folded into the single one
    readonly property string _initials: "ㄱㄱㄴㄷㄷㄹㅁㅂㅂㅅㅅㅇㅈㅈㅊㅋㅌㅍㅎ"
    function groupOf(name) {
        const c = String(name).trim().charAt(0)
        if (c === "") return "#"
        const u = c.toUpperCase(), code = c.charCodeAt(0)
        if (u >= "A" && u <= "Z") return u
        if (code >= 0xAC00 && code <= 0xD7A3) return _initials.charAt(Math.floor((code - 0xAC00) / 588))
        if (code >= 0x3131 && code <= 0x314E) {      // a name starting with a bare jamo (ㄱ..ㅎ)
            const k = "ㄱㄱㄴㄷㄷㄹㅁㅂㅂㅅㅅㅇㅈㅈㅊㅋㅌㅍㅎ"
            const i = "ㄱㄲㄴㄷㄸㄹㅁㅂㅃㅅㅆㅇㅈㅉㅊㅋㅌㅍㅎ".indexOf(c)
            if (i >= 0) return k.charAt(i)
        }
        return "#"
    }

    // fetched each time 모든 앱 is opened (cheap when nothing changed): after an install the RootModel
    // replaces its child model, and a kept one is empty (same as allapps)
    function refresh() {
        if (!apps)
            rootModel.refresh()
        const prev = apps
        apps = rootModel.modelForRow(0)
        if (!apps) { lm.clear(); _names = []; firstRow = ({}); return }
        // 주의(성능): 이걸 바꾸면 느려져요 — 앱 목록이 그대로면 다시 만들지 않아요. 매번 만들면 모든 앱을 열 때마다 줄을 전부 새로 그려요
        if (apps === prev && apps.count === _names.length) {
            let same = true
            for (let i = 0; i < apps.count && same; i++)
                same = String(apps.data(apps.index(i, 0), Qt.DisplayRole) || "") === _names[i]
            if (same) return
        }
        let list = [], names = []
        for (let i = 0; i < apps.count; i++) {
            const name = String(apps.data(apps.index(i, 0), Qt.DisplayRole) || "")
            names.push(name)
            const g = groupOf(name)
            list.push({ name: name, letter: g, row: i, gi: groups.indexOf(g) })
        }
        list.sort((a, b) => a.gi - b.gi || a.name.localeCompare(b.name, "ko"))
        let first = {}
        for (let i = 0; i < list.length; i++)
            if (first[list[i].letter] === undefined) first[list[i].letter] = i
        _names = names
        firstRow = first
        lm.clear()
        lm.append(list)
        list_.currentIndex = 0
    }
    Component.onCompleted: refresh()

    function launch(i) {
        if (!apps || i < 0 || i >= lm.count) return
        apps.trigger(lm.get(i).row, "", null)
        if (host) host.close()
    }
    // keyboard entry from the search field / back button / power button
    function enter() {
        jumping = false
        if (lm.count === 0) return
        if (list_.currentIndex < 0 || list_.currentIndex >= lm.count) list_.currentIndex = 0
        list_.positionViewAtIndex(list_.currentIndex, ListView.Contain)
        list_.forceActiveFocus(Qt.TabFocusReason)
    }
    function reset() {
        jumping = false
        list_.currentIndex = 0
        list_.positionViewAtBeginning()
    }
    function openJump(letter) {
        jumpGrid.cur = Math.max(0, groups.indexOf(letter))
        jumping = true
        jumpGrid.forceActiveFocus()
    }
    // the list again, its first row of that letter at the top, and the keys (↑ ↓ Enter go on from there)
    function jumpTo(letter) {
        const i = firstRow[letter]
        if (i === undefined) return
        jumping = false
        list_.currentIndex = i
        list_.positionViewAtIndex(i, ListView.Beginning)
        list_.forceActiveFocus()
    }
    // Esc: closes the letter grid (true) or tells the caller to go back to 고정됨 (false)
    function closeJump() {   // not "escape": a global JS function, illegal as a QML method name
        if (!jumping) return false
        jumping = false
        list_.forceActiveFocus()
        return true
    }

    ListModel { id: lm }

    // ---------------------------------------------------------------- list
    ListView {
        id: list_
        anchors.fill: parent
        visible: !root.jumping
        clip: true
        model: lm
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: false          // keys below: ↑ on the first row goes back to the search field
        activeFocusOnTab: false
        T.ScrollBar.vertical: TScrollBar {}

        // keyboard selection: shown only while the list has the keys (hover has its own highlight)
        highlightMoveDuration: Theme.slideMs
        highlight: Rectangle {
            radius: Theme.rMd
            color: Theme.accentSoft
            visible: list_.activeFocus
        }

        section.property: "letter"
        section.criteria: ViewSection.FullString
        section.delegate: Item {
            id: sec
            required property string section
            width: list_.width - 12
            height: 36
            Rectangle {
                x: 0
                anchors.verticalCenter: parent.verticalCenter
                width: 32
                height: 28
                radius: Theme.rSm
                color: secMouse.containsMouse ? Theme.hover : "transparent"
                Text {
                    anchors.centerIn: parent
                    text: sec.section
                    font.family: Theme.font
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    color: Theme.text1
                }
                MouseArea {
                    id: secMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: root.openJump(sec.section)
                }
            }
        }

        Keys.onPressed: (e) => {
            const n = lm.count
            if (Theme.isActivate(e)) { if (!e.isAutoRepeat) root.launch(currentIndex) }
            else if (e.key === Qt.Key_Down) { if (currentIndex < n - 1) currentIndex++ }
            else if (e.key === Qt.Key_Up) { if (currentIndex > 0) currentIndex--; else if (root.host) root.host.focusSearch() }
            else if (e.key === Qt.Key_Home) currentIndex = 0
            else if (e.key === Qt.Key_End) currentIndex = n - 1
            else if (e.key === Qt.Key_PageDown) currentIndex = Math.min(n - 1, currentIndex + 8)
            else if (e.key === Qt.Key_PageUp) currentIndex = Math.max(0, currentIndex - 8)
            else if (e.key === Qt.Key_Tab) { if (root.host) root.host.tabOut(true) }
            else if (e.key === Qt.Key_Backtab) { if (root.host) root.host.tabOut(false) }
            else { if (root.host) root.host.typeAhead(e); return }
            positionViewAtIndex(currentIndex, ListView.Contain)
            e.accepted = true
        }

        delegate: Item {
            id: appRow
            required property int index
            required property string name
            required property int row
            width: list_.width - 12     // room for the scroll bar
            height: 44
            Rectangle {
                anchors.fill: parent
                radius: Theme.rMd
                color: rowMouse.pressed ? Theme.hoverStrong : rowMouse.containsMouse ? Theme.hover : "transparent"
            }
            Kirigami.Icon {
                id: rowIcon
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                width: 24
                height: 24
                source: root.apps ? root.apps.data(root.apps.index(appRow.row, 0), Qt.DecorationRole) : ""
            }
            Text {
                anchors.left: rowIcon.right
                anchors.leftMargin: 14
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                text: appRow.name
                elide: Text.ElideRight
                font.family: Theme.font
                font.pixelSize: 13
                color: Theme.text1
            }
            MouseArea {
                id: rowMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: root.launch(appRow.index)
            }
        }
    }

    // ---------------------------------------------------------------- letter grid
    // every group; the ones without apps dimmed and not clickable. ← → ↑ ↓ + Enter work too, Esc closes it
    // (StartPanel's Esc), typing goes back to the search field
    Grid {
        id: jumpGrid
        visible: root.jumping
        anchors.horizontalCenter: parent.horizontalCenter
        y: 8
        columns: 7
        spacing: 4
        property int cur: 0
        Keys.onPressed: (e) => {
            const n = root.groups.length
            if (Theme.isActivate(e)) { if (!e.isAutoRepeat) root.jumpTo(root.groups[cur]) }
            else if (e.key === Qt.Key_Right) cur = Math.min(n - 1, cur + 1)
            else if (e.key === Qt.Key_Left) cur = Math.max(0, cur - 1)
            else if (e.key === Qt.Key_Down) cur = Math.min(n - 1, cur + columns)
            else if (e.key === Qt.Key_Up) cur = Math.max(0, cur - columns)
            else { if (root.host) root.host.typeAhead(e); return }
            e.accepted = true
        }
        Repeater {
            model: root.groups
            delegate: Rectangle {
                required property string modelData
                required property int index
                readonly property bool has: root.firstRow[modelData] !== undefined
                width: 56
                height: 48
                radius: Theme.rSm
                color: (cellMouse.containsMouse && has) || (jumpGrid.activeFocus && jumpGrid.cur === index) ? Theme.hover : "transparent"
                Text {
                    anchors.centerIn: parent
                    text: parent.modelData
                    font.family: Theme.font
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    color: parent.has ? Theme.text1 : Theme.text3
                }
                MouseArea {
                    id: cellMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: parent.has
                    onClicked: root.jumpTo(parent.modelData)
                }
            }
        }
    }
}
