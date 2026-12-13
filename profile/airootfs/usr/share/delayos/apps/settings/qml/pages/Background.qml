// 하는 일: 설정 › 개인 설정 › 배경 페이지예요. 배경 화면을 고르거나 내 사진을 배경으로 써요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 background 항목(file: "Background")을 보고 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../components"
import "../controls"

// 개인 설정 › 배경 [T 4:50–5:00]
SPage {
    id: pg
    Appearance { id: ap }
    function refresh() { ap.load() }
    property string picked: ""

    PreviewThumb {
        Layout.preferredWidth: 354; Layout.preferredHeight: 219
        width: 354; height: 219
        Layout.bottomMargin: 20
        wallpaper: ap.thumb(ap.cur, Theme.dark); dark: Theme.dark; taskbar: ap.st.layout === "taskbar"
    }
    SExpander {
        icon: "insert-image"
        iconColor: Theme.accentText
        title: qsTr("사진 선택")
        subtitle: qsTr("DelayOS 배경 화면. 다크 모드에서는 밤 버전이 있으면 그것을 사용합니다.")
        bodyPadding: 20
        Grid {
            id: grid
            Layout.fillWidth: true
            Layout.leftMargin: 42; Layout.rightMargin: 2
            readonly property int cols: width > 560 ? 4 : 3
            columns: cols
            columnSpacing: 12; rowSpacing: 10
            readonly property real cw: Math.floor((width - columnSpacing * (cols - 1)) / cols)
            Repeater {
                model: ap.walls
                Rectangle {
                    width: grid.cw; height: Math.round(grid.cw * 10 / 16)
                    radius: Theme.rSm
                    color: "transparent"
                    readonly property bool sel: ap.cur && ap.cur.id === modelData.id
                    // 배경 그림은 작게 줄여서(sourceSize) 뒤에서(asynchronous) 읽어요. 둘 중 하나라도 빼면 페이지가 멈칫해요.
                    Image {
                        id: wimg
                        clip: true
                        anchors.fill: parent; anchors.margins: parent.sel ? 4 : 0
                        source: "file://" + (Theme.dark ? modelData.night : modelData.day)
                        sourceSize: Qt.size(320, 180)
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        layer.enabled: false
                    }
                    RoundCorners { anchors.fill: wimg; r: parent.sel ? Theme.rSm - 4 : Theme.rSm; bg: Theme.card }
                    Rectangle { anchors.fill: parent; radius: Theme.rSm; color: "transparent"; border.width: parent.sel ? 2 : 0; border.color: Theme.accent }
                    Rectangle { anchors.fill: parent; radius: Theme.rSm; color: Qt.rgba(1,1,1,0.10); visible: wma.containsMouse && !parent.sel }
                    MouseArea {
                        id: wma; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, wma); anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        // 누르면 화면의 선택 표시를 먼저 바꾸고, 그다음 백엔드에 적용을 맡겨요. 실패하면 다시 읽어서 되돌려요.
                        onClicked: {
                            ap.st = Object.assign({}, ap.st, { wallpaper: modelData.id })
                            win.call("sb.appearance.set_wallpaper", [modelData.id], function(r) {
                                if (r && r.ok) win.toast(qsTr("배경을 변경했습니다")); else { win.toast(qsTr("배경을 바꾸지 못했습니다"), "g:cross"); ap.load() }
                            })
                        }
                    }
                }
            }
        }
    }
    Item { height: 6; Layout.fillWidth: true }
    SRow {
        icon: "folder-pictures"; title: qsTr("내 사진 사용"); subtitle: qsTr("사진 폴더에서 이미지를 골라 배경으로 사용합니다")
        SButton { text: qsTr("찾아보기"); onClicked: browse.open() }
    }
    Loader {
        id: browse
        active: false
        function open() { active = true; item.open() }
        sourceComponent: Component {
            FileDialogShim { onPicked: (p) => win.call("sb.appearance.set_wallpaper", [p], function(r) { ap.load(); if (r && r.ok) win.toast(qsTr("배경을 변경했습니다")); else win.toast(qsTr("배경을 바꾸지 못했습니다"), "g:cross") }) }
        }
    }
}
