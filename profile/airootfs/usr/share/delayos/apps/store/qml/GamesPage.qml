// 하는 일: 스토어 "게임" 화면이에요. 게임 목록, 분류 고르기, 게임을 누르면 뜨는 설명 창.
// 부르는 곳: store/qml/main.qml (gamesPage)
import QtQuick
import QtQuick.Window
import QtQuick.Controls.Basic as C
import DelayUI
import DelaySys

// Store page "게임": the curated game catalog (/usr/share/delayos/store/games.json, storegames.py).
// Always visible. Every game says honestly how it runs on this PC:
//   DelayOS에서 바로  native Linux / Steam Proton / Flatpak
//   딜레이엔진으로 시도  only a Windows installer: try it in the Delay Engine (no guarantee)
//   지원 안 됨        neither
// "확인 필요" marks entries whose Linux status is uncertain.
Item {
    id: page
    property string cat: "popular"
    property string plat: ""             // "" | native | windows
    readonly property var d: gstore.cat
    readonly property var shown: {
        var l = d ? d.games : [], r = []
        for (var i = 0; i < l.length; i++)
            if (l[i].cats.indexOf(cat) >= 0 && (plat === "" || l[i].platform === plat)) r.push(l[i])
        return r
    }
    readonly property var sel: win.gameId && d ? gstore.game(win.gameId) : null
    function onOff(v) { return v === true ? qsTr("켜짐") : v === false ? qsTr("꺼짐") : qsTr("확인 불가") }
    Component.onCompleted: gstore.reload()
    // the cards fade up in place (swapMs) when the catalog first arrives and when a chip picks other games;
    // a reload after an install (same games, new buttons) does not move
    property bool seen: false
    onDChanged: if (d && !seen) { seen = true; gridIn.play() }
    onCatChanged: gridIn.play()
    onPlatChanged: gridIn.play()
    SAppear { id: gridIn; target: grid }

    // platform filter: a segmented control (one frame, the chosen part filled)
    component Seg: Rectangle {
        id: seg
        property var items: []          // [[id, label]]
        property string current: ""
        signal picked(string id)
        height: 32; radius: Theme.rSm; width: segRow.implicitWidth + 6
        color: Theme.card; border.width: 1; border.color: Theme.rim
        Row {
            id: segRow; x: 3; y: 3; spacing: 2
            Repeater {
                model: seg.items
                Rectangle {
                    id: part
                    readonly property bool sel: seg.current === modelData[0]
                    height: 26; radius: Theme.rSm - 3; width: partTxt.implicitWidth + 24
                    color: sel ? Theme.accentSoft : pma.containsMouse ? Theme.hover : "transparent"
                    SText { id: partTxt; anchors.centerIn: parent; text: modelData[1]; font.pixelSize: 12; font.weight: part.sel ? Font.DemiBold : Font.Normal; color: part.sel ? Theme.text1 : Theme.text2 }
                    MouseArea { id: pma; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(part, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, pma); anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: seg.picked(modelData[0]) }
                }
            }
        }
    }
    component Legend: Row {
        property string label: ""
        property string text: ""
        property color tone: Theme.success
        spacing: 8
        Rectangle { width: 10; height: 10; radius: 5; color: parent.tone; anchors.verticalCenter: parent.verticalCenter }
        SText { text: parent.label; font.pixelSize: 12; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
        SText { text: parent.text; role: "sub"; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.implicitHeight + 70
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        C.ScrollBar.vertical: C.ScrollBar { contentItem: Rectangle { implicitWidth: 4; radius: 2; color: Qt.rgba(0.5,0.5,0.5,0.4) } }
        Column {
            id: col
            width: page.width; spacing: 14
            SText { text: qsTr("게임"); font.pixelSize: 28; font.weight: Font.DemiBold }
            SText { width: parent.width; role: "sub"; font.pixelSize: 13; wrapMode: Text.Wrap; elide: Text.ElideNone
                text: qsTr("게임마다 이 PC에서 어떻게 실행되는지 그대로 알려 드립니다.") }
            Flow {
                width: parent.width; spacing: 18
                Legend { label: qsTr("DelayOS에서 바로"); text: qsTr("Steam·Flatpak으로 바로 실행"); tone: Theme.success }
                Legend { label: qsTr("딜레이엔진으로 시도"); text: qsTr("Windows용 설치 파일만 있음, 실행 보장 없음"); tone: "#9A5CD0" }
                Legend { label: qsTr("지원 안 됨"); text: qsTr("안티치트가 Linux를 막는 게임"); tone: "#8E8E95" }
                Legend { label: qsTr("확인 필요"); text: qsTr("직접 확인하지 못했거나 자주 바뀜"); tone: "#E0A030" }
            }
            ProtonCard { width: parent.width }
            TabStrip { width: parent.width; model: page.d ? page.d.categories : []; current: page.cat; onPicked: (id) => page.cat = id }
            Item {
                width: parent.width; height: 32
                Seg { anchors.verticalCenter: parent.verticalCenter; current: page.plat; onPicked: (id) => page.plat = id
                      items: [["", qsTr("전체")], ["native", qsTr("DelayOS에서 바로")], ["windows", qsTr("딜레이엔진으로 시도")]] }
                SText { anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; role: "sub"; font.pixelSize: 12
                    text: page.d ? qsTr("게임 %1개 · 전체 %2개 (바로 %3 · 딜레이엔진 %4)").arg(page.shown.length).arg(page.d.games.length).arg(page.d.counts.native).arg(page.d.counts.windows) : "" }
            }
            // a shelf of posters: the games of the chosen category that have one (the cards below show the rest)
            ListView {
                id: shelf
                width: parent.width; height: 210 + 26
                visible: count > 0
                orientation: ListView.Horizontal; spacing: 12; clip: true
                boundsBehavior: Flickable.StopAtBounds
                cacheBuffer: 400
                model: page.shown.filter(function(g) { return !!g.cover }).slice(0, 24)
                delegate: Item {
                    width: 140; height: shelf.height
                    Rectangle {
                        id: pst
                        width: 140; height: 210; radius: Theme.rMd; color: Theme.card
                        border.width: 1; border.color: Theme.rim
                        scale: pma2.pressed ? 0.97 : 1
                        Behavior on scale { NumberAnimation { duration: Theme.ms(80) } }
                        Image {
                            anchors.fill: parent; anchors.margins: 1
                            source: "file://" + modelData.cover
                            sourceSize: Qt.size(Math.ceil(140 * (Screen.devicePixelRatio || 1)), 0)
                            asynchronous: true; fillMode: Image.PreserveAspectCrop
                        }
                        Rectangle { anchors.fill: parent; anchors.margins: -2; radius: Theme.rMd + 2; color: "transparent"; border.width: 3; border.color: Theme.windowBg }
                        SLight { radius: pst.radius; lit: pma2.containsMouse || pma2.activeFocus; edge: false }
                        MouseArea { id: pma2; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; activeFocusOnTab: true
                                    onActiveFocusChanged: Theme.focusRing(pst, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, pma2)
                                    onClicked: win.gameId = modelData.id }
                    }
                    SText { y: 216; width: parent.width; text: modelData.nameKo; font.pixelSize: 12; elide: Text.ElideRight }
                }
                // a mouse wheel scrolls the page (a horizontal row would otherwise eat it); Shift + wheel this row
                WheelHandler { acceptedDevices: PointerDevice.Mouse
                    onWheel: (w) => {
                        if (w.modifiers & Qt.ShiftModifier)
                            shelf.contentX = Math.max(0, Math.min(shelf.contentWidth - shelf.width, shelf.contentX - w.angleDelta.y))
                        else
                            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - w.angleDelta.y))
                    } }
            }
            SSpinner { visible: !page.d; size: 28; anchors.horizontalCenter: parent.horizontalCenter }
            // The cards sit where the Flow put them (12 px apart, left to right, 256 px high), but only the
            // rows near the visible part of the page exist: a fixed set of cards is handed along while the
            // page scrolls, so 150 games cost what three screenfuls cost.
            // 주의(성능): 이걸 바꾸면 느려져요 — 보이는 줄 근처의 카드만 만들어서 돌려 써요 (150장을 다 만들지 않아요)
            Item {
                id: grid
                width: parent.width
                readonly property int cols: Math.max(2, Math.floor((width + 12) / 222))
                readonly property int cardW: Math.floor((width - (cols - 1) * 12 - 6) / cols)
                readonly property int rowH: 256 + 12
                readonly property int rows: Math.ceil(page.shown.length / cols)
                height: rows > 0 ? rows * rowH - 12 : 0
                readonly property real pageY: col.y + y               // in the page's scroll coordinates
                readonly property int firstRow: Math.max(0, Math.floor((flick.contentY - pageY) / rowH) - 1)
                readonly property int pool: (Math.ceil(flick.height / rowH) + 3) * cols
                readonly property int base: firstRow * cols
                Repeater {
                    model: grid.pool
                    GameCard {
                        required property int index
                        // each card keeps its game while that game is in the window of rows
                        readonly property int at: grid.base + ((index - grid.base) % grid.pool + grid.pool) % grid.pool
                        readonly property bool used: at < page.shown.length
                        visible: used
                        game: used ? page.shown[at] : ({})
                        x: (at % grid.cols) * (grid.cardW + 12)
                        y: Math.floor(at / grid.cols) * grid.rowH
                        width: grid.cardW
                        onOpen: win.gameId = game.id
                    }
                }
            }
            SText { visible: !!page.d && page.shown.length === 0; text: qsTr("이 조건에 맞는 게임이 없습니다."); role: "sub"; font.pixelSize: 13 }
            SText { width: parent.width; visible: !!page.d; role: "sub"; font.pixelSize: 11; wrapMode: Text.Wrap; elide: Text.ElideNone; lineHeight: 1.25
                text: qsTr("실행 여부는 %1 기준이며(Steam, areweanticheatyet.com, Flathub 확인) 게임 업데이트로 달라질 수 있습니다. 게임 그림과 이름, 상표는 각 소유자의 것입니다.").arg(page.d ? page.d.checked : "") }
        }
    }

    // ---- detail panel ---------------------------------------------------------------------
    Rectangle {
        id: dim
        visible: !!page.sel
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, Theme.dark ? 0.55 : 0.35)
        // opening: the dim and the panel are there in the first frame (35 %), the panel settles from 96 %
        // (fastMs); another game in the open panel cross-fades its content (swapMs)
        SAppear { id: dimIn; target: dim; duration: Theme.fastMs }
        SAppear { id: panelIn; target: panel; fromScale: 0.96; duration: Theme.fastMs }
        SAppear { id: swapIn; target: pcol }
        onVisibleChanged: if (visible) { dimIn.play(); panelIn.play() }
        Connections { target: win; function onGameIdChanged() { if (dim.visible && win.gameId !== "" && !panelIn._anim.running) swapIn.play() } }
        MouseArea { anchors.fill: parent; hoverEnabled: true; onClicked: win.gameId = ""; onWheel: (w) => w.accepted = true }
        Rectangle {
            id: panel
            readonly property var g: page.sel || ({})
            readonly property var a: g.act || ({})
            readonly property var job: page.sel ? gstore.job(g) : undefined
            anchors.centerIn: parent
            width: Math.min(600, parent.width - 40)
            height: Math.min(parent.height - 30, pcol.implicitHeight + 32)
            radius: Theme.rLg; color: Theme.windowBg
            border.width: 1; border.color: Theme.rim
            MouseArea { anchors.fill: parent }
            Flickable {
                anchors.fill: parent; anchors.margins: 16
                contentHeight: pcol.implicitHeight; clip: true; boundsBehavior: Flickable.StopAtBounds
                Column {
                    id: pcol
                    width: parent.width; spacing: 10
                    // the game's banner and title logo (a banner is 1280x413; others are cropped to it)
                    GameArt {
                        width: parent.width; height: Math.round(width * 413 / 1280)
                        game: panel.g; radius: Theme.rMd; maskColor: panel.color
                    }
                    Item {
                        width: parent.width; height: Math.max(tcol.implicitHeight, poster.visible ? poster.height : 0)
                        // its poster beside the name, when there is one
                        Image {
                            id: poster
                            visible: status === Image.Ready
                            width: 56; height: 84
                            source: panel.g.cover ? "file://" + panel.g.cover : ""
                            sourceSize: Qt.size(112, 168)
                            asynchronous: true; fillMode: Image.PreserveAspectCrop
                            Rectangle { anchors.fill: parent; anchors.margins: -2; radius: Theme.rXs + 2; color: "transparent"; border.width: 2; border.color: panel.color }
                        }
                        Column {
                            id: tcol
                            x: poster.visible ? poster.width + 12 : 0
                            anchors.verticalCenter: poster.visible ? parent.verticalCenter : undefined
                            width: parent.width - 40 - x; spacing: 2
                            SText { width: parent.width; text: panel.g.nameKo || ""; font.pixelSize: 20; font.weight: Font.DemiBold; wrapMode: Text.Wrap; elide: Text.ElideNone }
                            SText { width: parent.width; role: "sub"; font.pixelSize: 12
                                text: [panel.g.name !== panel.g.nameKo ? panel.g.name : "", panel.g.pub, panel.g.free ? qsTr("무료") : ""].filter(function(s) { return !!s }).join(" · ") }
                        }
                        SButton { anchors.right: parent.right; width: 30; implicitWidth: 30; implicitHeight: 30; radius: 15; icon: "g:cross"; onClicked: win.gameId = "" }
                    }
                    Row {
                        spacing: 6
                        Rectangle { height: 22; radius: 11; width: b1.implicitWidth + 18
                            readonly property color tone: panel.g.platform === "native" ? Theme.success : panel.g.platform === "windows" ? "#9A5CD0" : "#8E8E95"
                            color: Qt.rgba(tone.r, tone.g, tone.b, 0.18)
                            SText { id: b1; anchors.centerIn: parent; text: panel.g.badge || ""; color: Theme.dark ? Qt.lighter(parent.tone, 1.25) : Qt.darker(parent.tone, 1.35); font.pixelSize: 12; font.weight: Font.DemiBold } }
                        Rectangle { visible: panel.g.verify === true; height: 22; radius: 11; width: b2.implicitWidth + 18; color: Qt.rgba(0.88, 0.63, 0.19, 0.18)
                            SText { id: b2; anchors.centerIn: parent; text: qsTr("확인 필요"); color: Theme.dark ? "#F0C060" : "#8A5A00"; font.pixelSize: 12; font.weight: Font.DemiBold } }
                        Rectangle { visible: panel.g.installed === true; height: 22; radius: 11; width: b3.implicitWidth + 18; color: Theme.card
                            SText { id: b3; anchors.centerIn: parent; text: qsTr("설치됨"); font.pixelSize: 12 } }
                    }
                    Rectangle {
                        width: parent.width; height: fcol.implicitHeight + 24; radius: Theme.rSm; color: Theme.card
                        Column {
                            id: fcol
                            x: 14; y: 12; width: parent.width - 28; spacing: 6
                            Repeater {
                                model: [[qsTr("실행 방식"), panel.g.howText || ""], [qsTr("안티치트"), panel.g.ac || qsTr("없음 / 해당 없음")]]
                                       .concat((panel.g.requires || []).length ? [[qsTr("요구 사항"), panel.g.requires.map(function(r) { return r.label + " " + page.onOff(r.ok) }).join(" · ")]] : [])
                                Row { spacing: 10
                                    SText { width: 70; text: modelData[0]; role: "sub"; font.pixelSize: 12 }
                                    SText { width: fcol.width - 80; text: modelData[1]; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone } }
                            }
                        }
                    }
                    SText { width: parent.width; visible: text !== ""; text: panel.g.note || ""; font.pixelSize: 13; wrapMode: Text.Wrap; elide: Text.ElideNone; lineHeight: 1.3 }
                    // Lite without Proton: a Steam game (most are Windows games) wants it
                    ProtonCard { width: parent.width; compact: true; show: panel.g.howType === "steam" }
                    // only a Windows installer: try it in the Delay Engine
                    Rectangle {
                        visible: panel.a.kind === "manual"
                        width: parent.width; height: mcol.implicitHeight + 24; radius: Theme.rSm; color: Theme.card
                        Column {
                            id: mcol
                            x: 14; y: 12; width: parent.width - 28; spacing: 8
                            SText { width: parent.width; text: qsTr("Windows용 설치 파일로 시도해 보세요"); font.pixelSize: 13; font.weight: Font.DemiBold }
                            SText { width: parent.width; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone; lineHeight: 1.25
                                text: qsTr("공식 사이트에서 Windows용 설치 파일(.exe)을 내려받아 두 번 클릭하면 딜레이엔진에서 실행됩니다. 런처나 보안 프로그램 때문에 실행되지 않을 수 있습니다.") }
                            Row { spacing: 8
                                SButton { visible: !!panel.g.page; implicitHeight: 32; radius: Theme.rSm; kind: "accent"; icon: "g:web"; text: qsTr("공식 사이트"); onClicked: sys.openUrl(panel.g.page) } }
                        }
                    }
                    Item {
                        width: parent.width; height: 36
                        visible: panel.a.kind === "run" || panel.a.kind === "dep" || panel.a.kind === "flatpak"
                        SButton {
                            visible: panel.job === undefined
                            width: 200; implicitHeight: 36; radius: Theme.rSm; kind: "accent"; fontSize: 13
                            enabled: gstore.busyId === ""
                            icon: panel.a.icon || ""; text: panel.a.label || ""
                            onClicked: gstore.act(panel.g)
                        }
                        Column {
                            visible: panel.job !== undefined
                            width: 260; anchors.verticalCenter: parent.verticalCenter; spacing: 6
                            SText { width: parent.width; role: "sub"; font.pixelSize: 12
                                text: (panel.a.kind === "dep" ? panel.a.dep.name + " " : "") + (panel.job && panel.job.frac > 0 ? qsTr("설치 중 %1%").arg(Math.round(panel.job.frac * 100)) : (panel.job ? panel.job.text : "")) }
                            SProgress { width: parent.width; thickness: 2; value: panel.job ? panel.job.frac : 0; indeterminate: !panel.job || panel.job.frac <= 0 }
                        }
                        SText { anchors.left: parent.left; anchors.leftMargin: 214; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                            visible: panel.job === undefined && panel.a.kind === "dep"; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone
                            text: qsTr("Steam이 없으면 먼저 설치합니다.") }
                    }
                    SText { width: parent.width; visible: !!panel.g.source; role: "sub"; font.pixelSize: 11; wrapMode: Text.Wrap; elide: Text.ElideNone
                        text: qsTr("확인 출처: ") + (panel.g.source || "") }
                }
            }
        }
    }
}
