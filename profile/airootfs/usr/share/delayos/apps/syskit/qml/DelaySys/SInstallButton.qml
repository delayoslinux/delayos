// 하는 일: 설치/제거 버튼과 그 아래 진행 막대를 한데 묶은 부품이에요.
// 부르는 곳: 부르는 곳을 찾지 못함 (qmldir에만 등록돼 있어요. 스토어는 store/qml/InstallAction.qml을 써요).
import QtQuick
import DelayUI

// Install button that morphs (Store cards and app page): "설치" -> a progress pill of the same size
// ("설치 중 42%", a line that grows) -> "열기". Only opacity, scale and translation move:
//  - 설치 pressed: the progress pill is there in the first frame; the button shrinks (0.94) and fades off it
//  - finished: the "열기" button is there at once and settles from 0.92 with a light spring over the pill
// Instant with motion 0 (게이밍, 최소, potato). The progress layer is only built while a job runs.
Item {
    id: root
    property bool installed: false
    property var job: undefined                  // store.jobs[id]: { frac, text } while installing / removing
    readonly property bool busy: job !== undefined && job !== null
    property string installText: qsTr("설치")
    property string openText: qsTr("열기")
    property string openKind: "ghost"            // the 열기 button's look (the app page uses "accent")
    property real fontSize: 12.5
    signal install()
    signal open()
    implicitWidth: 120
    implicitHeight: 32

    // keyboard: the button is the Tab stop (SButton); nothing to press while busy
    readonly property real _r: height / 2

    onBusyChanged: {
        if (Theme.motion <= 0) { btn.opacity = busy ? 0 : 1; btn.scale = 1; return }
        morph.stop()
        if (busy) {                               // button -> progress: the button goes off the pill (already
            btn.opacity = 0.55; btn.scale = 0.97  // half through in the first frame, so the pill shows at once)
            morphOut.start()
        } else {                                  // progress -> 열기: the new button is on top at once
            morphOut.stop()
            btn.opacity = 1; btn.scale = 0.92
            morph.start()
        }
    }
    ParallelAnimation {
        id: morphOut
        NumberAnimation { target: btn; property: "opacity"; to: 0; duration: Theme.swapMs; easing.type: Easing.OutCubic }
        NumberAnimation { target: btn; property: "scale"; to: 0.94; duration: Theme.swapMs; easing.type: Easing.OutCubic }
    }
    NumberAnimation { id: morph; target: btn; property: "scale"; to: 1; duration: Theme.ms(220); easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeSpring }

    // progress pill (under the button)
    Loader {
        id: prog
        anchors.fill: parent
        active: root.busy || morphOut.running || morph.running
        visible: active
        sourceComponent: Rectangle {
            radius: root._r
            color: Theme.accentSoft
            border.width: 1
            border.color: Theme.accentBorder
            readonly property real frac: root.job && root.job.frac > 0 ? Math.min(1, root.job.frac) : (root.busy ? 0 : 1)
            readonly property bool indeterminate: root.busy && !(root.job && root.job.frac > 0)
            SText {
                anchors.centerIn: parent
                anchors.verticalCenterOffset: -2
                width: parent.width - 20
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: !root.busy ? root.openText
                    : root.job.frac > 0 ? (root.job.text === "제거 중" || root.job.text === qsTr("제거 중") ? qsTr("제거 중") : qsTr("설치 중 %1%").arg(Math.round(root.job.frac * 100)))
                    : root.job.text === "제거 중" ? qsTr("제거 중") : root.job.text === "대기 중" ? qsTr("대기 중") : root.job.text === "준비 중" ? qsTr("준비 중")
                    : (root.job.text || qsTr("대기 중"))
                font.pixelSize: root.fontSize - 0.5
                font.weight: Font.DemiBold
            }
            // the line: inside the straight part of the pill; grows by translation in a clipped strip
            Item {
                id: strip
                x: root._r; width: parent.width - 2 * root._r
                y: parent.height - 7; height: 3
                clip: true
                Rectangle { anchors.fill: parent; radius: 1.5; color: Theme.dark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08) }
                Rectangle {
                    visible: !parent.parent.indeterminate
                    width: strip.width; height: 3; radius: 1.5
                    color: Theme.accent
                    x: -strip.width * (1 - parent.parent.frac)
                    Behavior on x { NumberAnimation { duration: Theme.ms(200); easing.type: Easing.OutCubic } }
                }
                Rectangle {
                    id: seg
                    visible: parent.parent.indeterminate
                    width: strip.width * 0.4; height: 3; radius: 1.5
                    color: Theme.accent
                    NumberAnimation on x {
                        running: seg.visible
                        loops: Animation.Infinite
                        from: -seg.width; to: strip.width
                        duration: 1300
                        easing.type: Easing.InOutQuad
                    }
                }
            }
        }
    }
    SButton {
        id: btn
        anchors.fill: parent
        opacity: root.busy ? 0 : 1        // (the morph sets it from here on)
        visible: opacity > 0
        enabled: !root.busy
        radius: root._r
        fontSize: root.fontSize
        kind: root.installed ? root.openKind : "accent"
        icon: root.installed ? "window-new" : "download"
        text: root.installed ? root.openText : root.installText
        onClicked: root.installed ? root.open() : root.install()
    }
}
