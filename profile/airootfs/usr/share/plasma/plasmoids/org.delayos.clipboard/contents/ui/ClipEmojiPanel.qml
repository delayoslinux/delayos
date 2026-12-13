// 하는 일: 클립보드 기록과 이모지를 고르는 패널이에요 (탭 두 개).
// 부르는 곳: plasmoids/org.delayos.clipboard/contents/ui/main.qml (LazyPopup).
import QtQuick
import org.kde.plasma.private.clipboard as Klipper
import org.kde.plasma.emoji as Emoji
import DelayUI
import DelayShell

// §6.5: 360x460 glass panel at the bottom-right, slide-in from the bottom.
// Tabs "이모지" / "클립보드" (active: lighter pill + 16x2 accent underline).
PopupWindow {
    id: panel
    panelWidth: 360
    panelHeight: 460
    radius: Theme.rPopup
    animation: "slide"

    property string tab: "clipboard"
    property int clipCurrent: 0
    onClipCurrentChanged: if (clipList) clipList.positionViewAtIndex(clipCurrent, ListView.Contain)   // keys move off screen otherwise

    onAboutToShow: {
        clipCurrent = 0
        emojiSearch.text = ""
        emojiCat = recentModel.count > 0 ? "recent" : "smileys"
    }
    // the hidden emoji field keeps the key focus once it had it: Enter then pasted an emoji and Delete
    // edited that field instead of acting on the selected clip
    function focusTab() {
        if (tab === "emoji") { emojiSearch.forceActiveFocus(); return }
        // 순서 중요: 이모지 칸의 focus 를 먼저 꺼야 해요. 안 끄면 키 포커스가 곧바로 그 칸으로 돌아가요
        emojiSearch.focus = false       // else the scope hands the focus straight back to it
        keyScope.forceActiveFocus()
    }
    onShownChanged: if (shown) focusTab()
    onTabChanged: {
        // a switch back within the animation left the pane that went half faded and off its place; shown
        // again without the animation (opened on that tab by its shortcut, or motion off meanwhile) it stayed so
        tabIn.stop()
        clipTab.opacity = 1; emojiTabItem.opacity = 1; clipShift.x = 0; emojiShift.x = 0
        if (!shown) return
        focusTab()
        // the tab's page comes in from its side (이모지 is the left tab), drawn at once, settling in swapMs
        if (Theme.motion <= 0) return
        tabIn.pane = tab === "emoji" ? emojiTabItem : clipTab
        tabIn.tr = tab === "emoji" ? emojiShift : clipShift
        tabIn.dx = tab === "emoji" ? -14 : 14
        tabIn.start()
    }
    ParallelAnimation {
        id: tabIn
        property Item pane: null
        property var tr: null
        property real dx: 0
        NumberAnimation { target: tabIn.pane; property: "opacity"; from: 0.5; to: 1; duration: Theme.swapMs; easing.type: Easing.OutCubic }
        NumberAnimation { target: tabIn.tr; property: "x"; from: tabIn.dx; to: 0; duration: Theme.swapMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeOut }
    }
    Clipper { id: clipper }

    // ------------------------------------------------------------- models
    Klipper.HistoryModel { id: history }
    // clips removed with the mouse (the bin, 모두 지우기) or by Klipper itself: the keyboard selection stays on a row
    Connections { target: history; function onCountChanged() { if (panel.clipCurrent > history.count - 1) panel.clipCurrent = Math.max(0, history.count - 1) } }

    Emoji.EmojiModel { id: emojiModel }
    Emoji.RecentEmojiModel { id: recentModel }
    Emoji.SearchModelFilter { id: searchModel; sourceModel: emojiModel; search: emojiSearch.displayText }
    // tab -> plasma-emojier categories (Unicode groups)
    readonly property var emojiTabs: [
        { id: "recent",  glyph: "clock",     title: Tr.t("최근 사용"),       cats: [] },
        { id: "smileys", glyph: "smile",     title: Tr.t("스마일리 및 사람"), cats: ["Smileys and Emotion", "People and Body"] },
        { id: "animals", glyph: "paw",       title: Tr.t("동물 및 자연"),     cats: ["Animals and Nature"] },
        { id: "food",    glyph: "utensils",  title: Tr.t("음식 및 음료"),     cats: ["Food and Drink"] },
        { id: "travel",  glyph: "plane",     title: Tr.t("여행 및 장소"),     cats: ["Travel and Places"] },
        { id: "activity",glyph: "ball",      title: Tr.t("활동"),            cats: ["Activities"] },
        { id: "objects", glyph: "lightbulb", title: Tr.t("사물"),            cats: ["Objects"] },
        { id: "symbols", glyph: "symbols",   title: Tr.t("기호"),            cats: ["Symbols"] },
        { id: "flags",   glyph: "flag",      title: Tr.t("깃발"),            cats: ["Flags"] }
    ]
    property string emojiCat: "recent"
    readonly property var emojiTab: emojiTabs.find(t => t.id === emojiCat) || emojiTabs[0]
    Emoji.CategoryModelFilter { id: catA; sourceModel: emojiModel; category: panel.emojiTab.cats[0] || "" }
    Emoji.CategoryModelFilter { id: catB; sourceModel: emojiModel; category: panel.emojiTab.cats[1] || "-" }

    function pickEmoji(text, desc) {
        clipper.copyText(text)
        recentModel.includeRecent(text, desc)
        panel.close()
    }
    function pickClip(uuid) {
        history.moveToTop(uuid)     // becomes the current clipboard content
        panel.close()
    }

    FocusScope {
        id: keyScope
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: panel.close()
        Keys.onPressed: event => {
            if (panel.tab !== "clipboard") return
            if (event.key === Qt.Key_Down) { panel.clipCurrent = Math.max(0, Math.min(history.count - 1, panel.clipCurrent + 1)); event.accepted = true }
            else if (event.key === Qt.Key_Up) { panel.clipCurrent = Math.max(0, panel.clipCurrent - 1); event.accepted = true }
            else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                const item = clipList.itemAtIndex(panel.clipCurrent)
                if (item) panel.pickClip(item.uuid)
                event.accepted = true
            } else if (event.key === Qt.Key_Delete) {
                const item = clipList.itemAtIndex(panel.clipCurrent)
                if (item) {
                    history.remove(item.uuid)
                    Qt.callLater(() => panel.clipCurrent = Math.max(0, Math.min(panel.clipCurrent, history.count - 1)))
                }
                event.accepted = true
            }
        }

        // ------------------------------------------------------ tabs
        Row {
            x: 8
            y: 8
            spacing: 4
            Repeater {
                model: [{ id: "emoji", glyph: "smile", label: Tr.t("이모지") }, { id: "clipboard", glyph: "clipboard", label: Tr.t("클립보드") }]
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool active: panel.tab === modelData.id
                    width: tabRow.implicitWidth + 20
                    height: 30
                    radius: Theme.rSm
                    color: active ? Qt.rgba(1, 1, 1, Theme.dark ? 0.10 : 0.6) : (tabMouse.containsMouse ? Theme.hover : "transparent")
                    Row {
                        id: tabRow
                        anchors.centerIn: parent
                        spacing: 6
                        Glyph { name: parent.parent.modelData.glyph; size: 14; color: parent.parent.active ? Theme.accent : Theme.text2; anchors.verticalCenter: parent.verticalCenter }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: parent.parent.modelData.label
                            font.family: Theme.font
                            font.pixelSize: 13
                            font.weight: parent.parent.active ? Font.DemiBold : Font.Normal
                            color: parent.parent.active ? Theme.text1 : Theme.text2
                        }
                    }
                    Rectangle {
                        visible: parent.active
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        width: 16
                        height: 2
                        radius: 1
                        color: Theme.accent
                    }
                    MouseArea { id: tabMouse; anchors.fill: parent; hoverEnabled: true; onClicked: panel.tab = parent.modelData.id }
                }
            }
        }

        // ------------------------------------------------------ clipboard tab
        Item {
            id: clipTab
            visible: panel.tab === "clipboard"
            transform: Translate { id: clipShift }
            x: 8
            y: 46
            width: parent.width - 16
            height: parent.height - 46 - 28

            Text {
                y: 4
                text: Tr.t("클립보드 기록")
                font.family: Theme.font
                font.pixelSize: 14
                font.weight: Font.DemiBold
                color: Theme.text1
            }
            Rectangle {
                anchors.right: parent.right
                y: 0
                width: clearText.implicitWidth + 16
                height: 24
                radius: Theme.rSm
                color: clearMouse.containsMouse ? Theme.pressed : Theme.buttonBg
                visible: history.count > 0
                Text {
                    id: clearText
                    anchors.centerIn: parent
                    text: Tr.t("모두 지우기")
                    font.family: Theme.font
                    font.pixelSize: 12
                    color: Theme.text1
                }
                MouseArea { id: clearMouse; anchors.fill: parent; hoverEnabled: true; onClicked: history.clearHistory() }
            }
            Text {
                anchors.centerIn: parent
                visible: history.count === 0
                text: Tr.t("복사한 항목이 여기에 표시됩니다.")
                font.family: Theme.font
                font.pixelSize: 12
                color: Theme.text2
            }
            ListView {
                id: clipList
                y: 34
                width: parent.width
                height: parent.height - 34
                clip: true
                spacing: 8
                model: history
                boundsBehavior: Flickable.StopAtBounds
                // a deleted clip slides out to the right and fades, the ones below move up into its place;
                // a new clip (copied while the panel is open) settles in at the top (opacity / translation)
                remove: Transition { enabled: Theme.motion > 0
                    ParallelAnimation {
                        NumberAnimation { property: "opacity"; to: 0; duration: Theme.ms(170); easing.type: Easing.OutCubic }
                        NumberAnimation { property: "x"; to: 48; duration: Theme.ms(170); easing.type: Easing.OutCubic }
                        NumberAnimation { property: "scale"; to: 0.96; duration: Theme.ms(170); easing.type: Easing.OutCubic } } }
                removeDisplaced: Transition { enabled: Theme.motion > 0
                    NumberAnimation { property: "y"; duration: Theme.ms(180); easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeOut } }
                add: Transition { enabled: Theme.motion > 0
                    NumberAnimation { property: "opacity"; from: 0.5; to: 1; duration: Theme.listMs; easing.type: Easing.OutCubic } }
                addDisplaced: Transition { enabled: Theme.motion > 0
                    NumberAnimation { property: "y"; duration: Theme.listMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeOut } }
                moveDisplaced: Transition { enabled: Theme.motion > 0
                    NumberAnimation { property: "y"; duration: Theme.listMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeOut } }
                delegate: Rectangle {
                    id: card
                    required property var model
                    required property int index
                    required property var uuid
                    readonly property bool starred: !!model.starred
                    width: clipList.width
                    height: Math.max(40, Math.min(textItem.implicitHeight, 54) + 24)
                    radius: Theme.rMd
                    color: cardMouse.containsMouse ? Qt.rgba(1, 1, 1, Theme.dark ? 0.10 : 0.8) : Qt.rgba(1, 1, 1, Theme.dark ? 0.07 : 0.65)
                    border.width: index === panel.clipCurrent ? 1.5 : 0
                    border.color: Theme.accent
                    MouseArea {
                        id: cardMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: panel.pickClip(card.uuid)
                    }
                    Text {
                        id: textItem
                        x: 12
                        y: 12
                        width: parent.width - 12 - 64
                        text: String(card.model.display || "").substring(0, 300)
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                        font.family: Theme.font
                        font.pixelSize: 13
                        color: Theme.text1
                        textFormat: Text.PlainText
                    }
                    Row {
                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        y: 10
                        spacing: 10
                        Glyph {
                            name: card.starred ? "pin-filled" : "pin"
                            size: 14
                            color: card.starred ? Theme.accent : Theme.text2
                            MouseArea { anchors.fill: parent; anchors.margins: -5; onClicked: card.model.starred = !card.starred }
                        }
                        Glyph {
                            name: "trash"
                            size: 14
                            color: Theme.text2
                            MouseArea { anchors.fill: parent; anchors.margins: -5; onClicked: history.remove(card.uuid) }
                        }
                    }
                }
            }
        }

        // ------------------------------------------------------ emoji tab
        Item {
            id: emojiTabItem
            visible: panel.tab === "emoji"
            transform: Translate { id: emojiShift }
            x: 8
            y: 46
            width: parent.width - 16
            height: parent.height - 46 - 28

            Rectangle {
                id: searchBox
                width: parent.width
                height: 32
                radius: Theme.rSm
                color: Qt.rgba(1, 1, 1, Theme.dark ? 0.08 : 0.6)
                Glyph { x: 10; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 14; color: Theme.text2 }
                TextInput {
                    id: emojiSearch
                    x: 32
                    width: parent.width - 42
                    anchors.verticalCenter: parent.verticalCenter
                    font.family: Theme.font
                    font.pixelSize: 13
                    color: Theme.text1
                    clip: true
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !emojiSearch.text && !emojiSearch.preeditText
                        text: Tr.t("이모지 검색")
                        font: emojiSearch.font
                        color: Theme.text3
                    }
                    // ↓ / ↑ select an emoji in the grid (8 per row; ← → too once one is selected, before that they move
                    // the text cursor), Enter copies the selected one (the first when none is selected). Before only
                    // the first search result could be picked from the keyboard.
                    onAccepted: if (emojiGrid.count > 0) emojiGrid.pickCurrent()
                    onDisplayTextChanged: emojiGrid.keyNav = false
                    Keys.onPressed: (e) => {
                        const g = emojiGrid, n = g.count, c = 8
                        if (n === 0) return
                        if (e.key === Qt.Key_Down) { g.currentIndex = g.keyNav ? Math.min(n - 1, g.currentIndex + c) : 0; g.keyNav = true }
                        else if (e.key === Qt.Key_Up && g.keyNav) { if (g.currentIndex < c) g.keyNav = false; else g.currentIndex -= c }
                        else if (e.key === Qt.Key_Right && g.keyNav) g.currentIndex = Math.min(n - 1, g.currentIndex + 1)
                        else if (e.key === Qt.Key_Left && g.keyNav) g.currentIndex = Math.max(0, g.currentIndex - 1)
                        else return
                        g.positionViewAtIndex(g.currentIndex, GridView.Contain)
                        e.accepted = true
                    }
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 2
                    color: Theme.accent
                    visible: emojiSearch.activeFocus
                }
            }
            Row {
                id: catRow
                y: 40
                width: parent.width
                visible: emojiSearch.displayText === ""
                Repeater {
                    model: panel.emojiTabs
                    delegate: Rectangle {
                        required property var modelData
                        width: catRow.width / 9
                        height: 30
                        radius: Theme.rSm
                        color: panel.emojiCat === modelData.id ? Theme.buttonBg : (cMouse.containsMouse ? Theme.hover : "transparent")
                        Glyph {
                            anchors.centerIn: parent
                            name: parent.modelData.glyph
                            size: 16
                            color: panel.emojiCat === parent.modelData.id ? Theme.accent : Theme.text2
                        }
                        Rectangle {
                            visible: panel.emojiCat === parent.modelData.id
                            anchors.bottom: parent.bottom
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 12
                            height: 2
                            color: Theme.accent
                        }
                        MouseArea { id: cMouse; anchors.fill: parent; hoverEnabled: true; onClicked: panel.emojiCat = parent.modelData.id }
                    }
                }
            }
            Text {
                id: sectionTitle
                y: emojiSearch.displayText === "" ? 78 : 42
                text: emojiSearch.displayText !== "" ? Tr.t("검색 결과") : panel.emojiTab.title
                font.family: Theme.font
                font.pixelSize: 12
                font.weight: Font.DemiBold
                color: Theme.text2
            }
            GridView {
                id: emojiGrid
                y: sectionTitle.y + 20
                width: parent.width
                height: parent.height - y
                cellWidth: width / 8
                cellHeight: 36
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: emojiSearch.displayText !== "" ? searchModel
                     : panel.emojiCat === "recent" ? recentModel : catA
                property bool keyNav: false
                onModelChanged: keyNav = false
                function pickCurrent() { const it = itemAtIndex(keyNav ? currentIndex : 0); if (it) panel.pickEmoji(it.emoji, it.desc) }
                // the key selection: shown in the frame of the key, slides to the next cell (translation)
                highlightFollowsCurrentItem: false
                highlight: Rectangle {
                    visible: emojiGrid.keyNav && emojiGrid.currentItem !== null
                    x: emojiGrid.currentItem ? emojiGrid.currentItem.x + (emojiGrid.cellWidth - 32) / 2 : 0
                    y: emojiGrid.currentItem ? emojiGrid.currentItem.y + 2 : 0
                    width: 32; height: 32; radius: Theme.rSm
                    color: Theme.accentSoft; border.width: 2; border.color: Theme.accent
                    Behavior on x { enabled: Theme.motion > 0; NumberAnimation { duration: Theme.slideMs; easing.type: Easing.OutCubic } }
                    Behavior on y { enabled: Theme.motion > 0; NumberAnimation { duration: Theme.slideMs; easing.type: Easing.OutCubic } }
                }
                footer: panel.emojiTab.cats.length > 1 && emojiSearch.displayText === "" ? secondCat : null
                delegate: EmojiCell {}
                Text {
                    anchors.centerIn: parent
                    visible: emojiGrid.count === 0
                    text: panel.emojiCat === "recent" && emojiSearch.displayText === "" ? Tr.t("최근 사용한 이모지가 없습니다.") : Tr.t("결과 없음")
                    font.family: Theme.font
                    font.pixelSize: 12
                    color: Theme.text2
                }
            }
            Component {
                id: secondCat
                Flow {
                    width: emojiGrid.width
                    Repeater {
                        model: catB
                        delegate: EmojiCell { width: emojiGrid.cellWidth }
                    }
                }
            }
        }

        // footer hint
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 8
            text: Tr.t("클릭하여 복사한 다음 Ctrl+V로 붙여넣기")
            font.family: Theme.font
            font.pixelSize: 11
            color: Theme.text3
        }
    }

    component EmojiCell: Item {
        id: cell
        required property var model
        readonly property string emoji: model.display || ""
        readonly property string desc: model.toolTip || ""
        width: emojiGrid.cellWidth
        height: 36
        Rectangle {
            anchors.centerIn: parent
            width: 32
            height: 32
            radius: Theme.rSm
            color: Theme.hoverStrong
            visible: eMouse.containsMouse
        }
        Text {
            anchors.centerIn: parent
            text: cell.emoji
            font.family: "Noto Color Emoji"
            font.pixelSize: 22
        }
        MouseArea {
            id: eMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: panel.pickEmoji(cell.emoji, cell.desc)
        }
    }
}
