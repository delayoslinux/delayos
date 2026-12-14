// 하는 일: 설정 앱의 창이에요. 왼쪽 메뉴와 검색, 오른쪽 페이지를 바꿔 보여 주는 일을 해요.
// 부르는 곳: /usr/bin/delay-settings 가 syskit.run_app 으로 이 파일을 열어요.
import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import DelayUI
import DelaySys
import "registry.js" as Reg
import "controls"

Window {
    id: win
    width: Math.min(1091, Screen.desktopAvailableWidth - 40)       // §8.1: 1091x759 including the 28 px title bar
    height: Math.min(731, Screen.desktopAvailableHeight - 68)
    minimumWidth: Math.min(1000, Screen.desktopAvailableWidth - 40)   // narrower, the pages clip (measured at 760: buttons and sliders cut off)
    minimumHeight: 520
    visible: true
    title: qsTr("설정")
    color: Theme.windowBg

    property string page: resolve(appArgs.length && appArgs[0].indexOf("-") !== 0 ? appArgs[0].replace(/^delay-settings:\/*/, "") : "")[0]
    // "id", "id#key", "alias" or "alias#key" -> [page id, row key]; an alias may itself name a row
    function resolve(s) {
        var parts = (s || "").replace(/\/$/, "").split("#"), id = parts[0], key = parts[1] || ""
        if (!Reg.pages[id]) {
            var t = (Reg.alias[id] || "system").split("#")
            id = Reg.pages[t[0]] ? t[0] : "system"; key = key || t[1] || ""
        }
        return [id, key]
    }
    property string pendingKey: ""
    property var me: ({ name: "", kind: "", avatar: "" })
    readonly property var navItems: Reg.nav
    readonly property string glyphDir: Qt.resolvedUrl("glyphs/")

    // ---- bridge helpers used by every page -------------------------------
    function call(name, args, cb) {
        var from = page
        sys.call(name, args || [], function(s) {
            var r = null
            try { r = JSON.parse(s) } catch (e) { r = { error: "parse" } }
            if (r && r.error) console.warn("[settings]", name, r.error)
            if (!cb) return
            // a slow backend call may answer after its page was unloaded: that is not an error
            try { cb(r) } catch (e) { if (win.page === from) console.warn("[settings]", name, e) }
        })
    }
    function toast(t, icon) { toastItem.show(t, icon) }
    function navIcon(id) { return glyphDir + "nav-" + id + ".svg" }
    function glyph(name) { return glyphDir + name + ".svg" }
    function pageInfo(id) { return Reg.pages[id] || Reg.pages.system }
    function topOf(id) { var p = pageInfo(id), n = 0; while (p.parent && n++ < 5) { id = p.parent; p = pageInfo(id) } return id }

    function go(id, key) {
        if (!id) return
        var r = resolve(id)
        id = r[0]; key = key || r[1]
        if (id === page && key && curItem) { curItem.highlightKey(key); return }
        pendingKey = key
        page = id
    }
    function handleArgs(a) {
        if (!a || a.length === 0 || a[0].indexOf("-") === 0) return
        go(a[0].replace(/^delay-settings:\/*/, "").replace(/\/$/, ""))
    }
    // KDE's animation speed ([KDE] AnimationDurationFactor, DelayOS default 0.25 = Theme.motion 1; 0 in
    // 게임 모드 and for "즉시"): read at start and whenever the window is activated (a file read, no process)
    function readMotion() {
        var f = parseFloat(sys.kread("kdeglobals", "KDE", "AnimationDurationFactor"))
        var m = isNaN(f) ? 1 : Math.max(0, Math.min(2, f / 0.25))
        // (Theme.motion and Theme.ms() are in DelayUI since the motion change; an older DelayUI has fixed durations)
        if (Theme.motion !== undefined && Theme.motion !== m) Theme.motion = m
        // performance mode (delay-perfmode writes [DelayOS] PerfMode): 절전 gives the opaque look (Theme.lite)
        var pm = sys.kread("kdeglobals", "DelayOS", "PerfMode") || "balanced"
        if (Theme.perfMode !== undefined && Theme.perfMode !== pm) Theme.perfMode = pm
    }
    // 창이 다시 앞으로 올 때마다 애니메이션 속도 설정을 다시 읽어요 (다른 곳에서 바뀌었을 수 있어서).
    onActiveChanged: if (active) readMotion()

    Component.onCompleted: {
        var _ac = sys.accent(); if (_ac) Theme.accent = _ac
        Theme.dark = sys.dark()
        readMotion()
        handleArgs(appArgs)
        showPage()
        call("sb.accounts.me", [], function(r) { if (r && !r.error) win.me = r })
    }
    Connections {
        target: sys
        function onAccentChanged(a) { if (a) Theme.accent = a }
        function onDarkChanged(d) { Theme.dark = d }
        function onActivated(a) { win.handleArgs(a); win.raise(); win.requestActivate(); sys.raiseWindow() }
    }

    // ---- pages -----------------------------------------------------------
    // 주의(성능): 이걸 바꾸면 느려져요 — 페이지는 한 번 만들고 계속 둬요. 열 때마다 새로 만들면 2~9ms씩 걸려요.
    // Building a page (its rows) takes 2 to 9 ms, showing a built one again under 1 ms (measured). So a
    // page is built once and kept; going back to it only shows it again (its refresh() reloads the data,
    // see SPage). After the window is up, the pages not built yet are also built in the background, one
    // at a time and in slices between frames (asynchronous incubation, hidden, nothing loaded): then even
    // the first visit of a page only shows it. Not on PCs with less than about 6 GB (only a few pages are
    // kept there, the least recently shown one goes first).
    property var pageComps: ({})          // file -> Component
    property var pageItems: ({})          // file -> page item
    property var pageOrder: []            // files, least recently shown first
    property var curItem: null
    property string shownPage: ""
    property int keepPages: 64
    property bool prebuild: true
    property var incubating: null         // { file, inc } of the page being built in the background
    property var _hooked: ({})            // file -> the Component whose statusChanged prebuildNext listens to
    onPageChanged: showPage()
    function pageComp(f, async) {
        var c = pageComps[f]
        if (!c || c.status === Component.Error || c.status === Component.Null) {
            c = Qt.createComponent("pages/" + f + ".qml", async ? Component.Asynchronous : Component.PreferSynchronous); pageComps[f] = c
        }
        return c
    }
    function pageProps(id, dir, hidden) {
        var pi = pageInfo(id)
        var p = { width: pageStack.width, height: pageStack.height, title: pi.title, enterDir: dir,
                  parentTitle: pi.parent ? Reg.pages[pi.parent].title : "", parentPage: pi.parent || "",
                  rootTitle: (pi.parent && Reg.pages[pi.parent].parent) ? Reg.pages[Reg.pages[pi.parent].parent].title : "", rootPage: pi.parent ? (Reg.pages[pi.parent].parent || "") : "" }
        if (hidden) { p.visible = false; p.prebuilt = true }
        return p
    }
    function adopt(f, it) {
        it.width = Qt.binding(function() { return pageStack.width })
        it.height = Qt.binding(function() { return pageStack.height })
        it.navigate.connect(win.go)
        pageItems[f] = it
    }
    function showPage() {
        var id = page
        if (id === shownPage && curItem) return
        var pi = pageInfo(id), prev = shownPage, f = pi.file
        var pp = prev ? pageInfo(prev) : null
        var dir = !pp ? 0 : pi.parent === prev ? 1 : pp.parent === id ? -1 : 0
        // another page of the same category: sideways in the order of the registry (a later page comes in
        // from the right, an earlier one from the left) instead of rising in place; another category rises
        if (pp && dir === 0 && topOf(prev) === topOf(id)) {
            var order = Object.keys(Reg.pages), a = order.indexOf(prev), b = order.indexOf(id)
            if (a >= 0 && b >= 0 && a !== b) dir = b > a ? 1 : -1
        }
        if (!pageItems[f] && incubating && incubating.file === f) {      // being built in the background: finish it now
            var job = incubating
            job.inc.forceCompletion()
            if (!pageItems[f] && job.inc.status === Component.Ready) adopt(f, job.inc.object)
            incubating = null; prebuildTimer.restart()
        }
        var it = pageItems[f]
        if (it) {
            it.visible = true
            it.reshow(dir)
        } else {
            var c = pageComp(f, false)
            if (c.status === Component.Loading) c = Qt.createComponent("pages/" + f + ".qml")   // still on the loader thread: compile now
            if (c.status !== Component.Ready) { console.warn("[settings]", f, c.errorString()); return }
            it = c.createObject(pageStack, pageProps(id, dir, false))
            if (!it) { console.warn("[settings]", f, "could not be created"); return }
            adopt(f, it)
        }
        if (curItem && curItem !== it) curItem.visible = false
        curItem = it
        shownPage = id
        var o = pageOrder.filter(function(x) { return x !== f }); o.push(f)
        while (o.length > keepPages) { var old = o.shift(); if (pageItems[old]) { pageItems[old].destroy(); delete pageItems[old] } }
        pageOrder = o
        if (pendingKey) {
            var k = pendingKey; pendingKey = ""
            Qt.callLater(function() { if (win.curItem) win.curItem.highlightKey(k) })
        }
    }
    // background building: the current page's neighbours first (its sub-pages, its parent's), then the rest
    // 주의(성능): 이걸 바꾸면 느려져요 — 남은 페이지를 뒤에서 하나씩 미리 만들어 둬서 처음 여는 페이지도 바로 떠요.
    function prebuildNext() {
        if (!prebuild || incubating) return
        var top = topOf(page), ids = []
        for (var id in Reg.pages) if (Reg.pages[id].parent === page || Reg.pages[id].parent === top) ids.push(id)
        for (id in Reg.pages) if (ids.indexOf(id) < 0) ids.push(id)
        for (var i = 0; i < ids.length; i++) {
            var f = pageInfo(ids[i]).file
            if (pageItems[f]) continue
            var c = pageComp(f, true)
            if (c.status === Component.Loading) {
                // one handler per component: this runs again (timer, showPage) while the file is still compiling,
                // and every call added another handler that stayed connected
                if (win._hooked[f] !== c) { win._hooked[f] = c; c.statusChanged.connect(function() { prebuildTimer.restart() }) }
                return
            }
            if (c.status !== Component.Ready) continue
            var inc = c.incubateObject(pageStack, pageProps(ids[i], 0, true), Qt.Asynchronous)
            if (!inc) continue
            var job = { file: f, inc: inc }
            incubating = job
            var done = function(st) {
                if (st === Component.Loading || st === Component.Null) return
                if (st === Component.Ready && !win.pageItems[job.file]) win.adopt(job.file, job.inc.object)
                if (win.incubating === job) win.incubating = null
                prebuildTimer.restart()
            }
            if (inc.status !== Component.Loading) done(inc.status)
            else inc.onStatusChanged = done
            return
        }
    }
    Timer { id: prebuildTimer; interval: 30; onTriggered: win.prebuildNext() }

    // After the window is up: the page files are compiled on the QML loader thread (asynchronous
    // components), then the pages are built as above.
    Timer {
        interval: 600; running: true
        onTriggered: {
            // 메모리가 적은 PC에서는 미리 만들기를 끄고(약 5.4GB 미만), 더 적으면(약 3.9GB 미만) 페이지를 4개만 남겨 둬요.
            var m = /MemTotal:\s+(\d+)/.exec(sys.readFile("/proc/meminfo"))
            var kb = m ? parseInt(m[1]) : 0
            if (kb && kb < 3900000) { win.keepPages = 4; win.prebuild = false; return }   // the compiled pages alone are 3 MB
            if (kb && kb < 5400000) win.prebuild = false     // every page built and kept: about 25 MB more (measured)
            for (var id in Reg.pages) win.pageComp(Reg.pages[id].file, true)
            win.prebuildNext()
        }
    }

    // ---- sidebar (§8.1): same colour as the body, no divider ---------------
    Item {
        id: sidebar
        width: 302
        anchors.top: parent.top; anchors.bottom: parent.bottom
        // user block
        Item {
            id: userBlock
            x: 13; y: 30; width: 286; height: 66
            Rectangle {
                id: avatar
                x: 8; anchors.verticalCenter: parent.verticalCenter
                width: 56; height: 56; radius: 28
                color: Theme.dark ? "#3A3A3F" : "#DADDE3"
                SText { anchors.centerIn: parent; text: (win.me.name || "?").charAt(0).toUpperCase(); font.pixelSize: 21; font.weight: Font.DemiBold; color: Theme.dark ? "#C9CCD3" : Theme.text2; visible: !avatarImg.visible }
                // the picture keeps its path when it is changed (~/.face.icon): the file's time in the URL makes
                // Qt load the new one (it showed the old picture until restart); the new one fades in
                Image { id: avatarImg; anchors.fill: parent; source: win.me.avatar ? "file://" + win.me.avatar + "?" + (win.me.avatarRev || 0) : ""; visible: status === Image.Ready; fillMode: Image.PreserveAspectCrop; sourceSize: Qt.size(112, 112); cache: false }
                SSwapIn { target: avatarImg; value: win.me.avatarRev }
                RoundCorners { visible: avatarImg.visible; r: 28; bg: Theme.windowBg }
            }
            Column {
                x: 82; anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                SText { text: win.me.name; font.pixelSize: 14; font.weight: Font.DemiBold; width: 196 }
                SText { text: win.me.kind; role: "sub"; font.pixelSize: 12; width: 196 }
            }
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.go("accounts") }
        }
        SField {
            id: search
            x: 13; y: 120
            width: 280
            placeholder: qsTr("설정 찾기")
            // 글자를 칠 때마다 결과 목록을 통째로 새로 만들어요 (많아야 12줄이라 가벼워요).
            onQueryChanged: { results.model = Reg.search(query); results.currentIndex = -1 }
            onAccepted: if (results.count > 0) results.pick(Math.max(0, results.currentIndex))
            onEscaped: text = ""
            onKeyDown: results.currentIndex = Math.min(results.count - 1, results.currentIndex + 1)
            onKeyUp: results.currentIndex = Math.max(0, results.currentIndex - 1)
        }
        ListView {
            id: nav
            x: 13; y: 167
            width: 286
            height: parent.height - y - 12
            interactive: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            spacing: 3
            model: win.navItems
            // keyboard: a Tab stop; ↑ ↓ open the previous / next category, → or Enter go into the page
            activeFocusOnTab: true
            readonly property int selIndex: { for (var i = 0; i < win.navItems.length; i++) if (win.navItems[i].id === win.topOf(win.page)) return i; return -1 }
            onActiveFocusChanged: Theme.focusRing(itemAtIndex(selIndex), activeFocus)
            onSelIndexChanged: if (activeFocus) { positionViewAtIndex(selIndex, ListView.Contain); Theme.focusRing(itemAtIndex(selIndex), true) }
            Keys.onPressed: (e) => {
                var k = e.key
                if (k === Qt.Key_Up || k === Qt.Key_Down) {
                    var i = Math.max(0, Math.min(win.navItems.length - 1, selIndex + (k === Qt.Key_Down ? 1 : -1)))
                    if (i !== selIndex) win.go(win.navItems[i].id)
                } else if (k === Qt.Key_Right || Theme.isActivate(e)) Theme.focusStep(nav, true)
                else return
                e.accepted = true
            }
            delegate: Rectangle {
                id: navDel
                readonly property bool sel: win.topOf(win.page) === modelData.id
                width: nav.width; height: 37; radius: Theme.rSm
                color: sel ? (Theme.dark ? Theme.card2 : "#E9E9EC") : nma.pressed ? Theme.hoverStrong : nma.containsMouse ? Theme.hover : "transparent"
                Behavior on color { ColorAnimation { duration: (Theme.ms ? Theme.ms(70) : 70) } }
                Rectangle {
                    x: 0; width: 3; radius: 1.5; anchors.verticalCenter: parent.verticalCenter; color: Theme.accent
                    height: 16
                    opacity: navDel.sel ? 1 : 0
                    // grows from its centre when the category is selected (a scale, no relayout)
                    transform: Scale { origin.y: 8; yScale: navDel.sel ? 1 : 0
                        Behavior on yScale { NumberAnimation { duration: (Theme.ms ? Theme.ms(140) : 140); easing.type: Easing.OutCubic } } }
                }
                Rectangle {
                    x: 8; anchors.verticalCenter: parent.verticalCenter
                    width: 28; height: 28; radius: Theme.rSm
                    color: Theme.dark ? "#2C2F37" : "#FFFFFF"
                    border.width: 1; border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.08)
                    Image { anchors.centerIn: parent; width: 18; height: 18; sourceSize: Qt.size(36, 36); source: win.navIcon(modelData.id) }
                }
                SText {
                    x: 46; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 54
                    text: modelData.label
                    font.pixelSize: 13
                    font.weight: navDel.sel ? Font.DemiBold : Font.Normal
                }
                MouseArea { id: nma; anchors.fill: parent; hoverEnabled: true; onClicked: win.go(modelData.id) }
            }
        }
    }

    // ---- content: the pages (see showPage) ---------------------------------
    Item {
        id: pageStack
        anchors.left: sidebar.right
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
    }

    // ---- search results dropdown (§8.1): 1.3x the field, 46 px rows --------
    MouseArea {
        anchors.fill: parent
        visible: resultsBox.visible
        onClicked: search.text = ""
        z: 50
    }
    Rectangle {
        // soft shadow under the dropdown
        z: 50; visible: resultsBox.visible; opacity: resultsBox.opacity
        x: resultsBox.x - 1; y: resultsBox.y + 2; width: resultsBox.width + 2; height: resultsBox.height + 3
        radius: Theme.rMd; color: Qt.rgba(0, 0, 0, Theme.dark ? 0.35 : 0.12)
    }
    Rectangle {
        id: resultsBox
        z: 51
        visible: search.query.length > 0
        // appears with a short fade and drop from the field (visible from the first frame)
        onVisibleChanged: if (visible) resultsIn.restart()
        transformOrigin: Item.Top
        ParallelAnimation {
            id: resultsIn
            NumberAnimation { target: resultsBox; property: "opacity"; from: 0.4; to: 1; duration: Theme.popMs; easing.type: Easing.OutCubic }
            NumberAnimation { target: resultsBox; property: "scale"; from: 0.97; to: 1; duration: (Theme.ms ? Theme.ms(150) : 150); easing.type: Easing.OutCubic }
        }
        x: search.x + 1; y: search.y + search.height + 6
        width: Math.round(search.width * 1.3)
        height: results.count === 0 ? 54 : Math.min(results.contentHeight + 12, win.height - y - 12)
        radius: Theme.rSm
        color: Theme.dark ? "#20222B" : "#FFFFFF"
        border.width: 1
        border.color: Theme.popupRim
        SText { visible: results.count === 0; anchors.centerIn: parent; text: qsTr("결과 없음"); role: "sub"; font.pixelSize: 13 }
        ListView {
            id: results
            anchors.fill: parent
            anchors.margins: 6
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            function pick(i) {
                var r = model[i]; if (!r) return
                search.text = ""
                win.go(r.page, r.key)
            }
            onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
            delegate: Rectangle {
                width: results.width; height: 46; radius: Theme.rSm
                color: (rma.containsMouse || index === results.currentIndex) ? Theme.hoverStrong : "transparent"
                Rectangle {
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    width: 26; height: 26; radius: Theme.rSm
                    color: Theme.dark ? "#33363F" : "#EAEAED"
                    Image { visible: !modelData.glyph; anchors.centerIn: parent; width: 16; height: 16; sourceSize: Qt.size(32, 32); source: modelData.glyph ? "" : win.navIcon(modelData.icon) }
                    SIcon { visible: !!modelData.glyph; anchors.centerIn: parent; size: 15; name: modelData.glyph || ""
                        tint: modelData.tint === "accent" ? Theme.accentText : (Theme.dark ? "#C9CCD3" : "#4A4F59") }
                }
                Column {
                    x: 48; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 56
                    spacing: 1
                    SText { width: parent.width; textFormat: Text.StyledText; text: Reg.mark(modelData.title, search.query, Theme.accentText); font.pixelSize: 13 }
                    SText { width: parent.width; role: "sub"; font.pixelSize: 12; text: modelData.crumb }
                }
                MouseArea { id: rma; anchors.fill: parent; hoverEnabled: true; onClicked: results.pick(index) }
            }
        }
    }

    SToast { id: toastItem; x: sidebar.width + (win.width - sidebar.width - width) / 2; anchors.horizontalCenter: undefined }
}
