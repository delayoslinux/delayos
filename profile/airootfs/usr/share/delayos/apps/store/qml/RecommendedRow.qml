// 하는 일: 홈 화면의 "추천 앱 한 번에 설치" 줄이에요.
// 부르는 곳: store/qml/main.qml (homePage)
import QtQuick
import DelayUI
import DelaySys

// Home: "추천 앱" bundle (replaces the old 추천 구성 다시 설치 / edition banner). The list is
// /usr/share/delayos/store/recommended.json (storeback.recommended(), read at run time: the installer may change
// it). One button installs every app of it that is not installed yet, through the Store's own installer queue
// (repository packages with pkexec + pacman, Flathub apps with libflatpak); every app shows its own progress.
Rectangle {
    id: rr
    property var apps: []
    readonly property var todo: apps.filter(function(a) { return !store.isInstalled(a) && a.source !== "aur" })
    readonly property int running: apps.filter(function(a) { return store.jobs[a.id] !== undefined }).length
    readonly property int doneCount: apps.filter(function(a) { return store.isInstalled(a) }).length
    // an app support left out in 앱 지원 is not offered here either: Waydroid (Android), Bottles (Windows programs)
    function wanted(a) {
        var k = (a.id + " " + (a.pkg || "")).toLowerCase()
        return !(win.chosen.android === false && k.indexOf("waydroid") >= 0)
            && !(win.chosen.windows === false && k.indexOf("bottles") >= 0)
    }
    function load() { win.call("storeback.recommended", [], function(r) { if (!r || !Array.isArray(r.apps)) return; var l = r.apps.filter(rr.wanted); if (!win.same(l, rr.apps)) rr.apps = l }) }
    function installAll() {
        var l = rr.todo
        for (var i = 0; i < l.length; i++)
            if (store.jobs[l[i].id] === undefined) store.install(l[i])
    }
    Component.onCompleted: load()
    Connections { target: installer; function onFinished(key, ok) { if (rr.apps.some(function(a) { return a.id === key })) rr.load() } }
    visible: apps.length > 0
    height: visible ? body.implicitHeight + 40 : 0
    radius: Theme.rLg
    color: Theme.card
    border.width: 1; border.color: Theme.rim
    // a thin accent edge on the left: this row is the Store's own suggestion
    Rectangle { x: 0; y: 18; width: 3; height: 28; radius: 1.5; color: Theme.accent }

    Column {
        id: body
        x: 22; y: 20; width: parent.width - 44
        spacing: 14
        Item {
            width: parent.width; height: Math.max(head.implicitHeight, 36)
            Column {
                id: head
                width: parent.width - allBtn.width - 20
                spacing: 3
                SText { text: qsTr("추천 앱 한 번에 설치"); font.pixelSize: 16; font.weight: Font.DemiBold }
                SText { width: parent.width; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone
                        text: rr.running > 0 ? qsTr("앱 %1개를 설치하고 있습니다. 창을 닫아도 설치는 끝까지 진행됩니다.").arg(rr.running)
                            : qsTr("많이 쓰는 앱 %1개를 한 번에 설치합니다. 이미 설치된 앱은 건너뜁니다.").arg(rr.apps.length) }
            }
            SButton {
                id: allBtn
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                implicitHeight: 36; width: Math.max(180, implicitWidth); radius: 18
                kind: "accent"; icon: rr.todo.length ? "download" : "g:check"
                enabled: rr.todo.length > 0 && rr.running === 0
                text: rr.running > 0 ? qsTr("설치 중 (%1/%2)").arg(rr.doneCount).arg(rr.apps.length)
                    : rr.todo.length === 0 ? qsTr("모두 설치됨") : qsTr("추천 앱 설치")
                onClicked: rr.installAll()
            }
        }
        Flow {
            width: parent.width; spacing: 8
            Repeater {
                model: rr.apps
                Rectangle {
                    id: chip
                    readonly property var job: store.jobs[modelData.id]
                    readonly property bool inst: store.isInstalled(modelData)
                    readonly property real frac: job && job.frac > 0 ? Math.min(1, job.frac) : 0
                    width: Math.max(150, Math.floor((body.width - 8 * 3) / 4)); height: 48
                    radius: Theme.rSm; clip: true
                    color: cma.containsMouse ? Theme.hoverStrong : Theme.hover
                    // the job's progress fills the chip from the left
                    Rectangle { visible: !!chip.job; width: parent.width * chip.frac; height: parent.height; color: Theme.accentSoft
                        Behavior on width { NumberAnimation { duration: Theme.ms(200) } } }
                    SAppIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 28; source: modelData.icon || ""; fallback: "application-x-executable" }
                    Column {
                        x: 46; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 54
                        SText { width: parent.width; text: modelData.name; font.pixelSize: 13; font.weight: Font.DemiBold; elide: Text.ElideRight }
                        SText {
                            width: parent.width; font.pixelSize: 11; elide: Text.ElideRight
                            color: chip.inst && !chip.job ? Theme.success : Theme.text3
                            text: chip.job ? (chip.frac > 0 ? qsTr("설치 중 %1%").arg(Math.round(chip.frac * 100)) : (chip.job.text || qsTr("대기 중")))
                                : chip.inst ? qsTr("설치됨")
                                : modelData.source === "aur" ? qsTr("터미널에서 설치")
                                : [win.fmtSize(modelData.size), win.srcShort(modelData.source, modelData.pkg)].filter(function(s) { return !!s }).join(" · ")
                        }
                    }
                    MouseArea { id: cma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(chip, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, cma)
                        onClicked: win.openApp(modelData) }
                }
            }
        }
    }
}
