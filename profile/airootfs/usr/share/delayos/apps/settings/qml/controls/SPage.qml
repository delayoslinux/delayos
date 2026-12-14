// 하는 일: 설정 페이지의 틀이에요. 큰 제목, 스크롤되는 내용 칸, 페이지가 들어오는 움직임, 검색한 줄로 가기를 맡아요.
// 부르는 곳: 설정 페이지 25개 모두 (qml/pages/*.qml). main.qml 이 reshow()와 highlightKey()를 불러요.
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C
import DelayUI
import DelaySys
import "."

// Settings page: breadcrumb title (28 px Semibold; parent text-2, › text-3) centred at y 43, content from y 86,
// rows 721 px wide in the default window (32 px left, 36 px right).
// A page is built once and kept (main.qml): refresh() is the page's own load, called when it is built and
// every time it is shown again; enter(dir) plays the page-in motion (dir 1: deeper page, from the right;
// -1: back to the parent, from the left; 0: another category, rising).
Item {
    id: page
    property string parentTitle: ""
    property string parentPage: ""
    property string rootTitle: ""
    property string rootPage: ""
    property string title: ""
    property int maxWidth: 1000
    property int enterDir: 0
    property bool prebuilt: false     // built in the background (main.qml): no data and no motion until shown
    default property alias content: col.data
    property alias column: col
    property alias flick: flick
    signal navigate(string pageId)

    // find a row with matching `key`, scroll it into view and flash it
    function highlightKey(k) {
        if (!k) return
        var it = findKey(col, k)
        if (it) {
            var p = it.mapToItem(col, 0, 0)
            scrollAnim.to = Math.max(0, Math.min(p.y - 80, flick.contentHeight - flick.height))
            scrollAnim.restart()
            if (it.highlight) it.highlight()
        }
    }
    function findKey(item, k) {
        for (var i = 0; i < item.children.length; i++) {
            var c = item.children[i]
            if (c.key !== undefined && c.key === k) return c
            var r = findKey(c, k)
            if (r) return r
        }
        return null
    }
    // shown again (kept page): start at the top with fresh data, like a new page
    function reshow(dir) {
        scrollAnim.stop(); flick.contentY = 0
        if (typeof page.refresh === "function") page.refresh()
        enter(dir)
    }
    // 주의(성능): 이걸 바꾸면 느려져요 — 움직임은 첫 프레임이 그려진 뒤에 시작해요(startAfterFrame). 바로 시작하면 클릭 반응이 늦어져요.
    function enter(dir) {
        enterDir = dir
        pageIn.stop()
        // no motion (게이밍 / 최소, KDE "즉시"): the page is complete in its first frame, no 35 % frame
        if (Theme.motion <= 0) { rise.x = 0; rise.y = 0; page.opacity = 1; return }
        rise.x = dir * 22; rise.y = dir === 0 ? 10 : 0; page.opacity = 0.35
        Theme.startAfterFrame(page, pageIn)      // (starting it here held up the click's first frame)
    }

    Row {
        id: crumb
        x: 32; y: 24
        height: 38
        spacing: 14
        SText {
            visible: page.rootTitle !== ""
            anchors.verticalCenter: parent.verticalCenter
            text: page.rootTitle
            font.pixelSize: 28; font.weight: Font.DemiBold
            color: rootMa.containsMouse ? Theme.text1 : Theme.text2
            MouseArea { id: rootMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.navigate(page.rootPage) }
        }
        SIcon { visible: page.rootTitle !== ""; name: Qt.resolvedUrl("../glyphs/chevron-right.svg"); size: 15; tint: Theme.text3; anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: 2 }
        SText {
            visible: page.parentTitle !== ""
            anchors.verticalCenter: parent.verticalCenter
            text: page.parentTitle
            font.pixelSize: 28; font.weight: Font.DemiBold
            color: crumbMa.containsMouse ? Theme.text1 : Theme.text2
            Behavior on color { ColorAnimation { duration: (Theme.ms ? Theme.ms(80) : 80) } }
            MouseArea { id: crumbMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.navigate(page.parentPage) }
        }
        SIcon { visible: page.parentTitle !== ""; name: Qt.resolvedUrl("../glyphs/chevron-right.svg"); size: 15; tint: Theme.text3; anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: 2 }
        SText { text: page.title; font.pixelSize: 28; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.topMargin: 86
        contentHeight: col.implicitHeight + 36
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        C.ScrollBar.vertical: C.ScrollBar {
            id: sb
            policy: C.ScrollBar.AsNeeded
            rightPadding: 4
            minimumSize: 0.08
            contentItem: Rectangle {
                implicitWidth: sb.hovered || sb.pressed ? 5 : 3; radius: width / 2
                color: Theme.dark ? Qt.rgba(1, 1, 1, sb.pressed ? 0.45 : 0.28) : Qt.rgba(0, 0, 0, sb.pressed ? 0.45 : 0.28)
                opacity: sb.active || sb.hovered ? 1 : 0.55
                Behavior on opacity { NumberAnimation { duration: (Theme.ms ? Theme.ms(200) : 200) } }
            }
        }
        NumberAnimation { id: scrollAnim; target: flick; property: "contentY"; duration: (Theme.ms ? Theme.ms(220) : 220); easing.type: Easing.OutCubic }
        ColumnLayout {
            id: col
            x: 32
            width: Math.min(flick.width - 32 - 36, page.maxWidth)
            spacing: 4
        }
    }

    // page-in: short fade (from 35 %, so the new page is there in the first frame) and slide
    opacity: 0.35
    transform: Translate { id: rise; y: 10 }
    // 뒤에서 미리 만든 페이지(prebuilt)는 여기서 자료를 읽지 않아요. 처음 보일 때 reshow()가 읽어요.
    Component.onCompleted: {
        if (prebuilt) return
        if (typeof page.refresh === "function") page.refresh()
        enter(enterDir)
    }
    ParallelAnimation {
        id: pageIn
        NumberAnimation { target: page; property: "opacity"; to: 1; duration: Theme.swapMs; easing.type: Easing.OutCubic }
        NumberAnimation { target: rise; property: "x"; to: 0; duration: Theme.pageMs; easing.type: Easing.OutCubic }
        NumberAnimation { target: rise; property: "y"; to: 0; duration: Theme.pageMs; easing.type: Easing.OutCubic }
    }
}
