// 하는 일: 설치 버튼이에요. 설치 → 진행률 → 열기로 바뀌어요.
// 부르는 곳: store/qml/AppCard.qml, AppPage.qml
import QtQuick
import DelayUI
import DelaySys

// The one install control of the Store (app tiles, app page, recommended bundle): 설치 / 받기 (Delay Engine) /
// 웹에서 열기 -> a pill that fills from the left with the percentage in it -> 열기. `big` is the app page's.
Item {
    id: ia
    property var app: ({})
    property bool big: false
    readonly property var job: app && app.id ? store.jobs[app.id] : undefined
    readonly property bool busy: job !== undefined
    readonly property bool installed: store.isInstalled(app)
    readonly property string src: app ? (app.source || "") : ""
    readonly property real frac: job && job.frac > 0 ? Math.min(1, job.frac) : 0
    implicitWidth: big ? 210 : 96
    implicitHeight: big ? 40 : 30

    function label() {
        if (installed) return qsTr("열기")
        if (src === "engine") return big ? qsTr("딜레이엔진으로 설치") : qsTr("받기")
        if (src === "web") return big ? qsTr("웹에서 열기") : qsTr("열기")
        if (src === "aur") return big ? qsTr("터미널에서 설치") : qsTr("설치")
        return qsTr("설치")
    }

    SButton {
        anchors.fill: parent
        visible: !ia.busy && !(ia.installed && ia.app.cli)
        radius: height / 2
        fontSize: ia.big ? 14 : 12
        kind: ia.installed && !ia.big ? "ghost" : "accent"
        icon: ia.installed ? "window-new" : ia.src === "web" ? "g:web" : ia.big ? "download" : ""
        text: ia.label()
        onClicked: ia.installed ? store.launch(ia.app) : store.install(ia.app)
    }
    // command-line tools (docker, 7-Zip …) have nothing to open
    Row {
        visible: !ia.busy && ia.installed && !!ia.app.cli
        anchors.centerIn: parent; spacing: 5
        SIcon { name: "g:check"; size: 13; tint: Theme.success; anchors.verticalCenter: parent.verticalCenter }
        SText { text: qsTr("설치됨"); role: "sub"; font.pixelSize: ia.big ? 13 : 12; anchors.verticalCenter: parent.verticalCenter }
    }
    // progress pill (only while a job for this app runs or waits)
    Rectangle {
        id: pill
        visible: ia.busy
        anchors.fill: parent
        radius: height / 2
        color: Theme.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05)
        border.width: 1; border.color: Theme.accentBorder
        clip: true
        Rectangle {
            visible: ia.frac > 0
            height: parent.height; radius: parent.radius
            width: Math.max(parent.height, parent.width * ia.frac)
            color: Theme.accentSoft
            Behavior on width { NumberAnimation { duration: Theme.ms(200); easing.type: Easing.OutCubic } }
        }
        Rectangle {          // waiting / preparing: a soft band that sweeps across
            id: sweep
            visible: ia.busy && ia.frac <= 0
            width: parent.width * 0.35; height: parent.height; radius: parent.radius
            color: Theme.accentSoft
            NumberAnimation on x { running: sweep.visible && Theme.motion > 0; loops: Animation.Infinite; from: -sweep.width; to: pill.width; duration: 1400; easing.type: Easing.InOutQuad }
        }
        SText {
            anchors.centerIn: parent; width: parent.width - 16
            horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
            font.pixelSize: ia.big ? 13 : 11; font.weight: Font.DemiBold
            text: !ia.job ? "" : store.removing[ia.app.id] ? qsTr("제거 중")
                : ia.frac > 0 ? (ia.big ? qsTr("설치 중 %1%").arg(Math.round(ia.frac * 100)) : Math.round(ia.frac * 100) + "%")
                : (ia.job.text || qsTr("대기 중"))
        }
    }
}
