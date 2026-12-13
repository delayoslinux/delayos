// 하는 일: 설정 › 개인 설정 › 마우스 포인터 페이지예요. 설치된 포인터 모양 중 하나를 고르고 크기를 정해요.
// (12-10: KDE의 kcm_cursortheme 창 대신)
// 부르는 곳: 개인 설정 페이지와 마우스 페이지의 "마우스 포인터" (registry.js의 cursors).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

SPage {
    id: pg
    property var c: ({ current: "", size: 24, themes: [] })
    property string picked: ""                // shown as chosen while the apply runs
    readonly property string cur: picked || c.current
    readonly property var sizes: {
        var l = [24, 32, 48, 64, 96]
        if (c.size && l.indexOf(c.size) < 0) { l = l.concat([c.size]); l.sort(function(x, y) { return x - y }) }
        return l
    }

    function load() { win.call("sb.looks.cursors", [], function(r) { if (r && !r.error) pg.c = r; pg.picked = "" }) }
    function refresh() { load() }
    function apply(theme, size, ctl) {
        pg.picked = theme
        win.call("sb.looks.set_cursor", [theme, size], function(r) {
            if (r && !r.error && r.ok === true) { pg.load(); return }
            pg.load()
            if (ctl) ctl.sync()
            win.toast(qsTr("마우스 포인터를 바꾸지 못했습니다"), "g:cross")
        })
    }
    Component.onCompleted: load()

    SRow {
        key: "c-size"; icon: "g:cursor"
        title: qsTr("크기"); subtitle: qsTr("마우스 포인터의 크기")
        SDropdown { id: sizeDd
            model: pg.sizes.map(function(s) { return String(s) })
            currentIndex: Math.max(0, pg.sizes.indexOf(pg.c.size))
            onActivated: (i) => pg.apply(pg.cur, pg.sizes[i], sizeDd) }
    }

    SHeader { text: qsTr("포인터 모양"); property string key: "c-theme"; function highlight() {} }
    Grid {
        id: grid
        Layout.fillWidth: true
        readonly property int cols: width > 560 ? 4 : 3
        columns: cols
        columnSpacing: 10; rowSpacing: 10
        readonly property real cw: Math.floor((width - columnSpacing * (cols - 1)) / cols)
        Repeater {
            model: pg.c.themes
            Rectangle {
                id: tile
                required property var modelData
                readonly property bool sel: pg.cur === modelData.id
                width: grid.cw; height: 104
                radius: Theme.rMd
                color: tma.containsMouse && !sel ? Theme.cardHover : Theme.card
                border.width: sel ? 2 : 1
                border.color: sel ? Theme.accent : (Theme.dark ? Qt.rgba(1, 1, 1, 0.035) : "#E9E9EC")
                // the theme's own arrow, made once by the backend from its left_ptr file (Xcursor -> PNG)
                Image {
                    visible: tile.modelData.preview !== ""
                    anchors.horizontalCenter: parent.horizontalCenter; y: 18
                    width: 40; height: 40
                    source: tile.modelData.preview ? "file://" + tile.modelData.preview : ""
                    sourceSize: Qt.size(40, 40)
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    smooth: true
                }
                SIcon { visible: !tile.modelData.preview; name: "g:cursor"; size: 28; tint: Theme.text2
                    anchors.horizontalCenter: parent.horizontalCenter; y: 24 }
                SText {
                    x: 8; width: parent.width - 16; y: 70
                    horizontalAlignment: Text.AlignHCenter
                    text: tile.modelData.name; elide: Text.ElideRight
                    font.pixelSize: 12; font.weight: tile.sel ? Font.DemiBold : Font.Normal
                    color: tile.sel ? Theme.text1 : Theme.text2
                }
                MouseArea {
                    id: tma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, tma)
                    onClicked: if (!tile.sel) pg.apply(tile.modelData.id, pg.c.size || 24, null)
                }
            }
        }
    }
}
