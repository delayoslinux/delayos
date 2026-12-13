// 하는 일: 계산기 창이에요. 위쪽 제목 줄, 모드 메뉴, 기록 패널을 그리고 지금 모드의 페이지를 불러와요.
// 부르는 곳: calc/main.py.
import QtQuick
import QtQuick.Templates as T
import DelayUI
import "engine.js" as E

// 계산기 (§9.4): 328×570, ☰ + mode title + history; nav drawer with calculators and converters.
TWindow {
    id: win
    width: 328
    height: 570
    minimumWidth: 300
    minimumHeight: 480
    title: qsTr("계산기")

    property string mode: "standard"     // standard | scientific | programmer | date | conv:<category>
    // kept while another mode is shown (the Loader destroys the page), as Windows does: memory, angle unit,
    // programmer base and word size
    property var calcMemory: []
    property string calcAngle: "DEG"
    property var progMemory: []
    property int progBase: 10
    property string progWord: "QWORD"
    readonly property var modeTitles: ({ standard: qsTr("표준"), scientific: qsTr("공학용"), programmer: qsTr("프로그래머"), date: qsTr("날짜 계산") })
    readonly property string modeTitle: mode.startsWith("conv:") ? E.catName(mode.substring(5)) : modeTitles[mode]
    readonly property bool hasHistory: mode === "standard" || mode === "scientific" || mode === "programmer"

    ListModel { id: historyModel }

    property bool stateLoaded: false
    Component.onCompleted: {
        const s = backend.loadState()
        if (s) { try { const o = JSON.parse(s); if (typeof o.mode === "string" && (["standard", "scientific", "programmer", "date"].indexOf(o.mode) >= 0 || (o.mode.startsWith("conv:") && E.CATS.indexOf(o.mode.substring(5)) >= 0))) mode = o.mode } catch (e) {} }
        stateLoaded = true
        keys.forceActiveFocus()
    }
    // a mode the user picks (the one read at start is already in the file: it was written back at every launch)
    onModeChanged: if (stateLoaded) backend.saveState(JSON.stringify({ mode: mode }))

    Item {
        id: keys
        anchors.fill: parent
        focus: true
        Keys.onPressed: (e) => {
            if (drawer.opened || histPanel.shown) { if (e.key === Qt.Key_Escape) { drawer.close(); histPanel.shown = false; e.accepted = true } return }
            if ((e.modifiers & Qt.ControlModifier) && e.key === Qt.Key_H) { histPanel.shown = true; e.accepted = true; return }
            if (pageLoader.item && pageLoader.item.key) e.accepted = pageLoader.item.key(e)
        }
        Shortcut { sequence: "Alt+1"; onActivated: win.mode = "standard" }
        Shortcut { sequence: "Alt+2"; onActivated: win.mode = "scientific" }
        Shortcut { sequence: "Alt+3"; onActivated: win.mode = "programmer" }
        Shortcut { sequence: "Alt+4"; onActivated: win.mode = "date" }
        Shortcut { sequences: [StandardKey.Copy]; onActivated: if (pageLoader.item && pageLoader.item.entry !== undefined) delayApp.copyText(pageLoader.item.entry) }
    }

    // header
    Item {
        id: header
        width: parent.width
        height: 48
        TIconButton { x: 6; anchors.verticalCenter: parent.verticalCenter; iconName: "menu"; box: 36; iconSize: 18; iconColor: Theme.text1; tip: qsTr("탐색 열기"); onClicked: drawer.open() }
        Text {
            x: 50
            anchors.verticalCenter: parent.verticalCenter
            text: win.modeTitle
            font.family: Theme.font
            font.pixelSize: 20
            font.weight: Font.DemiBold
            color: Theme.text1
        }
        TIconButton {
            visible: win.hasHistory
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            iconName: "history"; box: 36; iconSize: 17; iconColor: Theme.text1
            tip: qsTr("기록 (Ctrl+H)")
            onClicked: histPanel.shown = !histPanel.shown
        }
    }

    // 주의(성능): 이걸 바꾸면 느려져요 — 지금 모드의 페이지 하나만 만들어요. 모든 페이지를 만들면 시작이 늦어져요.
    Loader {
        id: pageLoader
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        sourceComponent: win.mode === "standard" || win.mode === "scientific" ? calcComp
                       : win.mode === "programmer" ? progComp
                       : win.mode === "date" ? dateComp : convComp
        // another mode: the new page is complete in its first frame and settles in (opacity + translation)
        property bool shownOnce: false
        transform: Translate { id: modeShift; y: 0 }
        onLoaded: { if (shownOnce && Theme.motion > 0) modeIn.restart(); shownOnce = true }
        ParallelAnimation {
            id: modeIn
            NumberAnimation { target: pageLoader; property: "opacity"; from: 0.35; to: 1; duration: Theme.pageMs; easing.type: Easing.OutCubic }
            NumberAnimation { target: modeShift; property: "y"; from: 10; to: 0; duration: Theme.pageMs; easing.type: Easing.OutCubic }
        }
    }
    Component { id: calcComp; CalcPage { sci: win.mode === "scientific"; history: historyModel; onSciChanged: clearAll()
                                        memory: win.calcMemory; angle: win.calcAngle
                                        onMemoryChanged: if (win.calcMemory !== memory) win.calcMemory = memory
                                        onAngleChanged: win.calcAngle = angle } }
    Component { id: progComp; ProgPage { history: historyModel
                                        memory: win.progMemory; base: win.progBase; word: win.progWord
                                        onMemoryChanged: if (win.progMemory !== memory) win.progMemory = memory
                                        onBaseChanged: win.progBase = base
                                        onWordChanged: win.progWord = word } }
    Component { id: dateComp; DatePage {} }
    Component { id: convComp; ConvPage { category: win.mode.startsWith("conv:") ? win.mode.substring(5) : "길이" } }

    // ---- history panel (slides up over the keypad) ----
    Rectangle {
        anchors.fill: parent
        color: Theme.scrim
        opacity: histPanel.shown ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.ms(140) } }
        MouseArea { anchors.fill: parent; onClicked: histPanel.shown = false }
    }
    Rectangle {
        id: histPanel
        property bool shown: false
        width: parent.width
        height: parent.height * 0.62
        y: shown ? parent.height - height : parent.height
        visible: y < parent.height
        color: Theme.popupBg
        radius: 10
        Behavior on y { NumberAnimation { duration: Theme.ms(160); easing.type: Easing.OutCubic } }
        Rectangle { width: parent.width; height: 10; anchors.bottom: parent.bottom; color: parent.color }
        Text {
            x: 16; y: 14
            text: qsTr("기록")
            font.family: Theme.font; font.pixelSize: 14; font.weight: Font.DemiBold; color: Theme.text1
        }
        Text {
            visible: historyModel.count === 0
            anchors.centerIn: parent
            text: qsTr("아직 기록이 없어요")
            font.family: Theme.font; font.pixelSize: 13; color: Theme.text2
        }
        ListView {
            anchors.fill: parent
            anchors.topMargin: 44
            anchors.bottomMargin: 48
            clip: true
            model: historyModel
            T.ScrollBar.vertical: TScrollBar {}
            delegate: Rectangle {
                required property string expr
                required property string result
                width: ListView.view.width
                height: 62
                color: hma.containsMouse ? Theme.hover : "transparent"
                Column {
                    anchors.right: parent.right; anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    Text { anchors.right: parent.right; text: expr; font.family: Theme.font; font.pixelSize: 12; color: Theme.text2 }
                    Text { anchors.right: parent.right; text: result; font.family: Theme.font; font.pixelSize: 20; font.weight: Font.DemiBold; color: Theme.text1 }
                }
                MouseArea {
                    id: hma; anchors.fill: parent; hoverEnabled: true
                    onClicked: { if (pageLoader.item && pageLoader.item.load) pageLoader.item.load(expr, result); histPanel.shown = false }
                }
            }
        }
        TIconButton {
            anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 8
            iconName: "trash"; tip: qsTr("기록 지우기"); enabled: historyModel.count > 0
            onClicked: historyModel.clear()
        }
    }

    // ---- navigation drawer ----
    Rectangle {
        anchors.fill: parent
        color: Theme.scrim
        opacity: drawer.opened ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.ms(140) } }
        MouseArea { anchors.fill: parent; onClicked: drawer.close() }
    }
    Rectangle {
        id: drawer
        property bool opened: false
        // 주의(성능): 이걸 바꾸면 느려져요 — 메뉴 항목 16개는 첫 화면이 뜬 뒤에 만들어요. 시작할 때 만들면 닫혀 있는 메뉴 때문에 창이 늦게 떠요.
        // The drawer's content (16 nav items, each with an icon shape) is built by the Loader below once the
        // window is up (drawerSoon, 400 ms after start) or at the first open(), whichever comes first, not
        // with the window: the drawer is closed at start. Expected: a few ms less before the first frame.
        // The Loader stands where the Flickable stood (same parent, same place among its siblings, same size).
        property bool built: false
        function open() { built = true; opened = true }
        function close() { opened = false; keys.forceActiveFocus() }
        width: Math.min(parent.width - 40, 280)
        height: parent.height
        x: opened ? 0 : -width - 2
        visible: x > -width - 2
        Behavior on x { NumberAnimation { duration: Theme.ms(160); easing.type: Easing.OutCubic } }
        color: Theme.popupBg
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.popupRim }
        Timer { id: drawerSoon; interval: 400; running: true; onTriggered: drawer.built = true }      // once: no idle work
        Loader {
            anchors.fill: parent
            active: drawer.built
            sourceComponent: Flickable {
                contentHeight: navCol.height + 16
                clip: true
                T.ScrollBar.vertical: TScrollBar {}
                Column {
                    id: navCol
                    width: parent.width
                    Item {
                        width: parent.width; height: 48
                        TIconButton { x: 6; anchors.verticalCenter: parent.verticalCenter; iconName: "menu"; box: 36; iconSize: 18; iconColor: Theme.text1; onClicked: drawer.close() }
                    }
                    TSectionHeader { x: 12; width: parent.width - 24; text: qsTr("계산기"); topGap: 6 }
                    Repeater {
                        model: [["standard", qsTr("표준"), "calculator"], ["scientific", qsTr("공학용"), "function"], ["programmer", qsTr("프로그래머"), "code"], ["date", qsTr("날짜 계산"), "calendar-days"]]
                        delegate: TNavItem {
                            required property var modelData
                            x: 6; width: navCol.width - 12; height: 36
                            text: modelData[1]; iconName: modelData[2]
                            selected: win.mode === modelData[0]
                            onClicked: { win.mode = modelData[0]; drawer.close() }
                        }
                    }
                    TSectionHeader { x: 12; width: parent.width - 24; text: qsTr("변환기") }
                    Repeater {
                        model: [["부피", "beaker"], ["길이", "ruler"], ["무게 및 질량", "scale"], ["온도", "thermometer"], ["에너지", "zap"], ["면적", "shapes"],
                                ["속도", "gauge"], ["시간", "clock"], ["전력", "power"], ["데이터", "drive"], ["압력", "gauge-speed"], ["각도", "rotate-ccw"]]
                        delegate: TNavItem {
                            required property var modelData
                            x: 6; width: navCol.width - 12; height: 36
                            text: E.catName(modelData[0]); iconName: modelData[1]
                            selected: win.mode === "conv:" + modelData[0]
                            onClicked: { win.mode = "conv:" + modelData[0]; drawer.close() }
                        }
                    }
                }
            }
        }
    }
}
