// 하는 일: 음량·밝기를 바꿀 때 화면 위쪽에 잠깐 뜨는 표시(OSD)예요. Plasma 기본 OSD 대신 이 파일이 쓰여요.
// 부르는 곳: plasmashell 이 불러요. usr/lib/systemd/user/plasma-plasmashell.service.d/delayos-osd.conf 가
//           QML_IMPORT_PATH=/usr/lib/delayos/qml 로 잡아 줘서 이 파일을 먼저 찾아요.
import QtQuick
import org.kde.plasma.core as PlasmaCore
import org.kde.kirigami as Kirigami
import org.kde.layershell as LayerShell
import DelayUI
import DelayShell

// DelayOS replacement for plasmashell's OSD (org.kde.plasma.workspace.osd / Osd), docs/ko/ui-spec.md §6.3.
// Loaded by plasmashell's Osd C++ class through QML_IMPORT_PATH=/usr/lib/delayos/qml (systemd drop-in
// plasma-plasmashell.service.d/delayos-osd.conf); the stock module stays untouched.
// C++ writes: timeout (read once), osdValue, osdMaxValue, osdAdditionalText, icon, showingProgress, visible.
PlasmaCore.Dialog {
    id: osd

    property int timeout: 2500
    property var osdValue
    property int osdMaxValue: 100
    property string osdAdditionalText: ""
    property string icon
    property bool showingProgress: false
    property bool animateOpacity: false

    // osdValue is already a percent; osdMaxValue is 100, or 150 with "raise maximum volume" (100 % showed as 67 %)
    readonly property int percent: showingProgress ? Math.round(Number(osdValue)) : 0
    readonly property string title: {
        if (!showingProgress)
            return String(osdValue ?? "")
        if (osdAdditionalText !== "")
            return osdAdditionalText
        const i = String(icon)
        if (i.indexOf("audio-volume") === 0 || i.indexOf("volume") >= 0) return Tr.t("음량")
        if (i.indexOf("microphone") >= 0) return Tr.t("마이크")
        if (i.indexOf("brightness") >= 0 || i.indexOf("display") >= 0) return Tr.t("밝기")
        if (i.indexOf("keyboard") >= 0) return Tr.t("키보드 백라이트")
        return ""
    }

    type: PlasmaCore.Dialog.Notification
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
    location: PlasmaCore.Types.Floating
    outputOnly: true
    backgroundHints: PlasmaCore.Dialog.StandardBackground
    visible: false

    // top-centre over the top bar, like the notification island
    LayerShell.Window.anchors: LayerShell.Window.AnchorTop
    LayerShell.Window.layer: LayerShell.Window.LayerOverlay
    LayerShell.Window.exclusionZone: -1
    LayerShell.Window.keyboardInteractivity: LayerShell.Window.KeyboardInteractivityNone
    LayerShell.Window.scope: "delayos-osd"

    onVisibleChanged: if (visible) islandIn.restart()

    mainItem: Item {
        width: 450 - osd.margins.left - osd.margins.right
        height: 65 - osd.margins.top - osd.margins.bottom

        Item {
            id: frame
            x: -osd.margins.left
            y: -osd.margins.top
            width: 450
            height: 65
            transform: Scale { id: hs; origin.x: frame.width / 2; xScale: 1 }

            Rectangle {
                anchors.fill: parent
                radius: Theme.rIsland
                color: Theme.dark ? "#0E1224" : Theme.glassDark
                border.width: 1
                border.color: Qt.rgba(1, 1, 1, Theme.dark ? 0.14 : 0.5)
                SLight { radius: Theme.rIsland }
            }
            Rectangle {
                id: tile
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                width: 36
                height: 36
                radius: Theme.rSm
                color: Theme.buttonBg
                Kirigami.Icon {
                    anchors.centerIn: parent
                    width: 20
                    height: 20
                    source: osd.icon
                    isMask: true
                    color: Theme.text1
                }
            }
            Column {
                anchors.left: tile.right
                anchors.leftMargin: 12
                anchors.right: osd.showingProgress ? pct.left : parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Text {
                    width: parent.width
                    visible: text !== ""
                    text: osd.title
                    elide: Text.ElideRight
                    font.family: Theme.font
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    color: Theme.text1
                    textFormat: Text.PlainText
                }
                Rectangle {
                    id: track
                    visible: osd.showingProgress
                    width: parent.width
                    height: 4
                    radius: 2
                    clip: true
                    color: Theme.dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.10)
                    // The fill is full width and slides (translation; the track clips): a growing width
                    // re-tessellated the rectangle on every key. A change while the OSD is up glides to the new
                    // value: the first frame is already 55 % of the way there (the % text is exact at once), the
                    // rest eases out in slideMs; a held volume key keeps retargeting from where the fill is.
                    // A fresh show (or motion 0: 절전 / potato) puts it in place.
                    // 주의(성능): 이걸 바꾸면 느려져요 — 채움 막대는 너비를 바꾸지 않고 옆으로 밀기만 해요. 너비를 바꾸면 키를 누를 때마다 도형을 다시 만들어요
                    Rectangle {
                        id: fill
                        readonly property real tx: -track.width * (1 - Math.max(0, Math.min(1, osd.percent / Math.max(1, osd.osdMaxValue))))
                        width: track.width
                        height: parent.height
                        radius: 2
                        color: osd.percent > 100 ? "#E6A817" : Theme.accent
                        Component.onCompleted: x = tx
                        onTxChanged: {
                            fillAnim.stop()
                            if (!osd.visible || Theme.motion <= 0 || Theme.slideMs <= 0 || track.width <= 0) {
                                x = tx
                                return
                            }
                            x = x + (tx - x) * 0.55
                            fillAnim.to = tx
                            Theme.startAfterFrame(osd, fillAnim)      // (not in this event: it would hold up the first frame)
                        }
                        NumberAnimation { id: fillAnim; target: fill; property: "x"; duration: Theme.slideMs; easing.type: Easing.OutCubic }
                    }
                }
            }
            Text {
                id: pct
                visible: osd.showingProgress
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                text: osd.percent + "%"
                font.family: Theme.font
                font.pixelSize: 12
                color: Theme.text2
            }
        }

        // island motion (§0.4): from 0.6 width, fade in, ~4 % overshoot
        ParallelAnimation {
            id: islandIn
            NumberAnimation { target: hs; property: "xScale"; from: 0.6; to: 1; duration: Theme.ms(240); easing.type: Easing.OutBack; easing.overshoot: 0.9 }
            NumberAnimation { target: frame; property: "opacity"; from: 0; to: 1; duration: Theme.ms(180); easing.type: Easing.OutCubic }
        }
    }
}
