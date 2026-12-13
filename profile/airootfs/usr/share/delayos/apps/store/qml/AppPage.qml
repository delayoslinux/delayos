// 하는 일: 앱 하나의 자세한 화면이에요 (이름, 설명, 스크린샷, 설치·열기·제거).
// 부르는 곳: store/qml/main.qml (appPage, 앱 카드를 누르면 열려요)
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C
import DelayUI
import DelaySys

// App page (DelayOS layout): a header panel washed with the accent, icon 88, name, maker, one-line summary and
// small facts (size, where it comes from in plain words, categories); the one big install / open control on the
// right with 제거 under it. Then screenshots (when AppStream has them), the description and a details list.
// Going back is the arrow in the title area (main.qml).
Flickable {
    id: page
    property string appId: ""
    property var a: null
    property bool loading: true
    readonly property var job: a ? store.jobs[a.id] : undefined
    readonly property bool installed: a ? store.isInstalled(a) : false
    property int srcIdx: 0
    // chosen install source (Flathub or the other one, when the app has both)
    readonly property var target: !a ? null : (srcIdx === 1 && a.alt) ? Object.assign({}, a, { source: a.alt.source, pkg: a.alt.pkg, pkgs: a.alt.pkg }) : a
    contentHeight: col.implicitHeight + 60
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    C.ScrollBar.vertical: C.ScrollBar { contentItem: Rectangle { implicitWidth: 4; radius: 2; color: Qt.rgba(0.5,0.5,0.5,0.4) } }
    // 어려운 부분: 답이 늦게 오면 그사이 다른 앱으로 바뀌었을 수 있어요. 같은 앱일 때만 답을 받아요.
    function load() { loading = true; var id = appId; win.call("storeback.details", [id], function(r) { if (id !== page.appId) return; page.loading = false; page.a = (r && !r.error) ? r : null; if (page.a) appIn.play() }) }
    SAppear { id: appIn; targets: [head, shots, descBox, infoBox]; fromScale: 0.99 }
    Component.onCompleted: load()
    // kept once built (KeptPage in main.qml): another app starts empty, the same app refreshes quietly
    onAppIdChanged: { if (!visible) { a = null; srcIdx = 0 } load() }
    function reshow() {
        contentY = 0; srcIdx = 0; shots.positionViewAtBeginning()
        if (loading) return
        var id = appId
        win.call("storeback.details", [id], function(r) { if (id !== page.appId) return; var v = (r && !r.error) ? r : null; if (!win.same(v, page.a)) page.a = v })
    }

    Column {
        id: col
        width: page.width
        spacing: 20
        SSpinner { visible: page.loading; size: 28; anchors.horizontalCenter: parent.horizontalCenter }
        SText { visible: !page.loading && !page.a; text: qsTr("이 앱을 찾지 못했습니다."); role: "sub"; font.pixelSize: 14 }

        // header panel
        Rectangle {
            id: head
            visible: !!page.a
            width: parent.width; height: headRow.implicitHeight + 48
            radius: Theme.rLg
            border.width: 1; border.color: Theme.rim
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, Theme.dark ? 0.20 : 0.12) }
                GradientStop { position: 0.7; color: Theme.card }
            }
            RowLayout {
                id: headRow
                x: 24; y: 24; width: parent.width - 48
                spacing: 22
                Rectangle {
                    Layout.alignment: Qt.AlignTop
                    width: 112; height: 112; radius: Theme.rLg
                    color: Theme.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(1, 1, 1, 0.8)
                    SAppIcon { anchors.centerIn: parent; size: 88; source: page.a ? (page.a.icon || "") : ""; fallback: "application-x-executable" }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    spacing: 5
                    SText { text: page.a ? page.a.name : ""; font.pixelSize: 28; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.Wrap; elide: Text.ElideNone }
                    Row { spacing: 6; visible: !!page.a && !!page.a.dev
                        SText { text: page.a ? (page.a.dev || "") : ""; role: "sub"; font.pixelSize: 13 }
                        SIcon { visible: !!page.a && page.a.verified; name: "g:check"; size: 13; tint: Theme.accentText; anchors.verticalCenter: parent.verticalCenter } }
                    SText { text: page.a ? (page.a.summary || "") : ""; font.pixelSize: 14; Layout.fillWidth: true; wrapMode: Text.Wrap; elide: Text.ElideNone }
                    Flow {
                        Layout.fillWidth: true; Layout.topMargin: 6
                        spacing: 6
                        Repeater {
                            model: page.a ? [win.srcWords(page.target ? page.target.source : page.a.source, page.target ? page.target.pkg : page.a.pkg), win.fmtSize(page.a.size)].concat(page.a.catLabels || []).filter(function(s) { return !!s }) : []
                            Rectangle {
                                height: 24; radius: 12; width: factTxt.implicitWidth + 20
                                color: Theme.dark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(0, 0, 0, 0.05)
                                SText { id: factTxt; anchors.centerIn: parent; text: modelData; font.pixelSize: 12 }
                            }
                        }
                    }
                }
                ColumnLayout {
                    Layout.alignment: Qt.AlignTop
                    spacing: 10
                    InstallAction { app: page.target || ({}); big: true; Layout.preferredWidth: 210; Layout.preferredHeight: 40 }
                    SDropdown {
                        visible: !!page.a && !!page.a.alt && !page.installed && !page.job && page.a.source !== "engine" && page.a.source !== "web"
                        Layout.preferredWidth: 210; implicitHeight: 32
                        model: page.a && page.a.alt ? [win.srcWords(page.a.source, page.a.pkg), win.srcWords(page.a.alt.source, page.a.alt.pkg)] : []
                        currentIndex: page.srcIdx
                        onActivated: (i) => page.srcIdx = i
                    }
                    SButton {
                        visible: page.installed && !page.job && !!page.a && page.a.removable !== false
                        Layout.preferredWidth: 210; implicitHeight: 32; radius: 16; kind: "ghost"; icon: "edit-delete"
                        text: qsTr("제거"); onClicked: store.removeAny(page.a)
                    }
                    SText { visible: !!page.a && page.a.source === "engine"; Layout.preferredWidth: 210; role: "sub"; font.pixelSize: 11; wrapMode: Text.Wrap; elide: Text.ElideNone
                            text: qsTr("제작사의 공식 설치 파일을 내려받아 딜레이엔진에서 엽니다.") }
                }
            }
        }
        // Lite without Proton: Steam (and Lutris, Heroic) runs Windows games with it
        ProtonCard { width: parent.width; show: !!page.a && win.protonApps.indexOf(page.a.id) >= 0 }
        // screenshots
        ListView {
            id: shots
            visible: !!page.a && !!page.a.shots && page.a.shots.length > 0
            width: parent.width; height: 280
            orientation: ListView.Horizontal
            spacing: 14
            clip: true
            model: page.a && page.a.shots ? page.a.shots : []
            boundsBehavior: Flickable.StopAtBounds
            delegate: Rectangle {
                height: 280; width: Math.max(160, img.status === Image.Ready ? img.implicitWidth * 280 / Math.max(1, img.implicitHeight) : 480)
                radius: Theme.rMd; color: Theme.card; clip: true
                border.width: 1; border.color: Theme.rim
                SSpinner { anchors.centerIn: parent; size: 22; visible: img.status === Image.Loading }
                Image { id: img; anchors.fill: parent; anchors.margins: 1; source: modelData; fillMode: Image.PreserveAspectFit; asynchronous: true; sourceSize.height: 560 }
            }
        }
        // description
        Column {
            id: descBox
            visible: !!page.a && (page.a.desc || "") !== ""
            width: parent.width; spacing: 8
            SText { text: qsTr("소개"); font.pixelSize: 17; font.weight: Font.DemiBold }
            SText { width: parent.width; text: page.a ? (page.a.desc || "") : ""; font.pixelSize: 13; wrapMode: Text.Wrap; elide: Text.ElideNone; lineHeight: 1.3 }
        }
        // details: one panel of label / value rows
        Column {
            id: infoBox
            visible: !!page.a
            width: parent.width; spacing: 8
            SText { text: qsTr("자세한 정보"); font.pixelSize: 17; font.weight: Font.DemiBold }
            Rectangle {
                width: parent.width; height: infoCol.implicitHeight; radius: Theme.rMd
                color: Theme.card; border.width: 1; border.color: Theme.rim
                Column {
                    id: infoCol
                    width: parent.width
                    Repeater {
                        model: page.a ? [
                            [qsTr("출처"), win.srcWords(page.a.source, page.a.pkg) + (page.a.source === "engine" && page.a.url ? " · " + page.a.url.split("/")[2] : "")],
                            [qsTr("크기"), win.fmtSize(page.a.size) || qsTr("설치할 때 확인")],
                            [qsTr("버전"), page.a.version || "—"],
                            [qsTr("라이선스"), page.a.license || "—"],
                            [qsTr("분류"), (page.a.catLabels || []).join(", ") || "—"]
                        ] : []
                        Item {
                            width: infoCol.width; height: 44
                            Rectangle { visible: index > 0; x: 16; width: parent.width - 32; height: 1; color: Theme.divider }
                            SText { x: 18; anchors.verticalCenter: parent.verticalCenter; width: 140; text: modelData[0]; role: "sub"; font.pixelSize: 13 }
                            SText { x: 170; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 190; text: modelData[1]; font.pixelSize: 13; elide: Text.ElideRight }
                        }
                    }
                }
            }
            Row {
                spacing: 8
                SButton { visible: !!page.a && !!page.a.home; kind: "link"; icon: "g:web"; text: qsTr("웹사이트"); onClicked: sys.openUrl(page.a.home) }
            }
        }
    }
}
