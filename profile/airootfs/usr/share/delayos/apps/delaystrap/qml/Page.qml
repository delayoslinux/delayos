import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C
import DelayUI
import DelaySys

// One launcher page: icon tile + 28 px title + one-line description, then a scrolling column.
// 부드러운 스크롤 (외관): mouse-wheel steps glide (a 180 ms animation of contentY) instead of jumping.
Item {
    id: page
    property string icon: ""
    property string title: ""
    property string subtitle: ""
    property int maxWidth: 860
    default property alias content: col.data
    property alias flick: flick

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.implicitHeight + head.height + 56
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        C.ScrollBar.vertical: C.ScrollBar { contentItem: Rectangle { implicitWidth: 4; radius: 2; color: Qt.rgba(0.5, 0.5, 0.5, 0.4) } }
        NumberAnimation on contentY { id: glide; running: false; duration: 180; easing.type: Easing.OutCubic }
        WheelHandler {
            enabled: app.ui.smooth && !app.lowEnd
            acceptedDevices: PointerDevice.Mouse
            onWheel: function(ev) {
                var to = (glide.running ? glide.to : flick.contentY) - ev.angleDelta.y * 1.2
                glide.stop(); glide.from = flick.contentY
                glide.to = Math.max(0, Math.min(to, flick.contentHeight - flick.height)); glide.start()
            }
        }

        RowLayout {
            id: head
            x: 32; y: 26; width: Math.min(page.width - 64, page.maxWidth)
            spacing: 14
            STile { visible: page.icon !== ""; icon: page.icon; glyph: Theme.accent; size: 44 }
            ColumnLayout {
                spacing: 2; Layout.fillWidth: true
                SText { text: page.title; role: "title" }
                SText { visible: page.subtitle !== ""; text: page.subtitle; role: "sub"; font.pixelSize: 13; Layout.fillWidth: true; wrapMode: Text.Wrap }
            }
        }
        ColumnLayout {
            id: col
            x: 32; y: head.y + head.height + 18
            width: Math.min(page.width - 64, page.maxWidth)
            spacing: 6
        }
    }
}
