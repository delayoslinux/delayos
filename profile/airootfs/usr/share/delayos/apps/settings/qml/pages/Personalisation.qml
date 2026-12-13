// 하는 일: 개인 설정 페이지예요. 라이트/다크 모드, 독·작업 표시줄 모양, 시작 메뉴 모양, 애니메이션 효과를 골라요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 file: "Personalisation"을 보고 pages/Personalisation.qml을 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../components"
import "../controls"

// 개인 설정 [W 4:51–4:57]
SPage {
    id: pg
    Appearance { id: ap }
    function refresh() { ap.load() }
    readonly property bool isTaskbar: ap.st.layout === "taskbar"

    function setMode(m) {
        ap.st = Object.assign({}, ap.st, { mode: m })
        // 자동 모드는 저녁 6시부터 아침 7시 전까지를 다크로 봐요. 화면부터 바꾸고 저장은 뒤에서 해요.
        Theme.dark = (m === "dark") || (m === "auto" && (new Date().getHours() < 7 || new Date().getHours() >= 18))
        win.call("sb.appearance.set_mode", [m])
    }
    function setLayout(l) {
        var old = ap.st.layout
        ap.st = Object.assign({}, ap.st, { layout: l })
        // not applied: the card the shell really has is shown again
        win.call("sb.appearance.set_layout", [l], function(r) { if (r && r.ok === false) { win.toast(qsTr("레이아웃 도구를 찾지 못했습니다"), "g:cross"); ap.st = Object.assign({}, ap.st, { layout: old }) } })
    }

    // live preview 220x134 + "적용할 모드 선택" with three 120x74 thumbnails
    // side by side; one under the other in a narrow window (the pair needs 626 px, a 760 px window gives 390)
    GridLayout {
        columns: pg.column.width < 630 ? 1 : 2
        Layout.fillWidth: true
        Layout.topMargin: 23
        Layout.bottomMargin: 40
        columnSpacing: 30; rowSpacing: 16
        PreviewThumb { wallpaper: ap.thumb(ap.cur, Theme.dark); dark: Theme.dark; taskbar: pg.isTaskbar }
        ColumnLayout {
            spacing: 12
            Layout.alignment: Qt.AlignTop; Layout.fillWidth: true
            Layout.topMargin: 6
            SText { text: qsTr("적용할 모드 선택"); font.weight: Font.DemiBold }
            Row {
                spacing: 8
                Repeater {
                    model: [{ id: "light", label: qsTr("라이트") }, { id: "dark", label: qsTr("다크") }, { id: "auto", label: qsTr("자동(일몰)") }]
                    Column {
                        id: modeItem
                        spacing: 7
                        readonly property bool sel: ap.st.mode === modelData.id
                        Item {
                            width: 120; height: 74
                            PreviewThumb {
                                id: mt
                                anchors.fill: parent; anchors.margins: modeItem.sel ? 3 : 0
                                radius: modeItem.sel ? 5 : 7
                                wallpaper: ap.thumb(ap.cur, modelData.id === "dark")
                                dark: modelData.id === "dark"
                                // auto = light on the left, dark on the right
                                Item {
                                    visible: modelData.id === "auto"
                                    x: parent.width / 2; width: parent.width / 2; height: parent.height; clip: true
                                    PreviewThumb { x: -parent.x; width: mt.width; height: mt.height; radius: 0; wallpaper: ap.thumb(ap.cur, true); dark: true; bg: "transparent" }
                                }
                                RoundCorners { visible: modelData.id === "auto"; r: mt.radius; bg: Theme.windowBg }
                            }
                            Rectangle { anchors.fill: parent; radius: Theme.rSm; color: "transparent"; border.width: 2; border.color: Theme.accentBorder; visible: modeItem.sel }
                            Rectangle { anchors.fill: parent; radius: Theme.rSm; color: Qt.rgba(1, 1, 1, 0.07); visible: mma.containsMouse && !modeItem.sel }
                            MouseArea { id: mma; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, mma); anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pg.setMode(modelData.id) }
                        }
                        SText { x: 2; text: modelData.label; font.pixelSize: 12; font.weight: modeItem.sel ? Font.DemiBold : Font.Normal; color: modeItem.sel ? Theme.text1 : Theme.text2 }
                    }
                }
            }
        }
    }

    SRow {
        icon: "insert-image"; iconColor: Theme.accentText; title: qsTr("배경")
        subtitle: ap.cur && ap.cur.own ? qsTr("내 사진: ") + ap.cur.name : qsTr("DelayOS 배경 화면: ") + (ap.cur ? ap.cur.name : "DelayOS Tide")
        chevron: true; onClicked: pg.navigate("background")
    }
    SRow {
        icon: win.navIcon("personalisation"); iconColor: "transparent"; title: qsTr("색")
        subtitle: ap.modeLabel + qsTr(" 모드, ") + ap.accentLabel(ap.st.accentName) + qsTr(" 강조색")
        chevron: true; onClicked: pg.navigate("colours")
    }

    SHeader { text: qsTr("독 및 작업 표시줄"); property string key: "dock"; function highlight() {} }
    Row {
        spacing: 10
        Layout.bottomMargin: 6
        LayoutCard { label: qsTr("독"); split: true; selected: ap.st.layout === "split"; onClicked: pg.setLayout("split") }
        LayoutCard { label: qsTr("작업 표시줄"); taskbar: true; selected: pg.isTaskbar; onClicked: pg.setLayout("taskbar") }
        LayoutCard { label: qsTr("독 및 상단 바"); selected: ap.st.layout === "dock"; onClicked: pg.setLayout("dock") }
    }
    SRow {
        key: "autohide"; icon: "view-fullscreen"; iconColor: Theme.accentText
        title: qsTr("독 자동 숨기기")
        subtitle: pg.isTaskbar ? qsTr("독 모양에서만 사용할 수 있습니다") : qsTr("화면 아래쪽을 가리키면 다시 나타납니다")
        enabled: !pg.isTaskbar
        SToggle { checked: ap.st.autohide; onToggled: (on) => { ap.st = Object.assign({}, ap.st, { autohide: on }); win.call("sb.appearance.set_autohide", [on], function(r) { if (!r || r.ok !== true) { win.toast(qsTr("설정을 바꾸지 못했습니다"), "g:cross"); ap.st = Object.assign({}, ap.st, { autohide: !on }) } }) } }
    }
    SHeader { text: qsTr("시작"); property string key: "start"; function highlight() {} }
    SRow {
        key: "allapps"; icon: "view-list-icons"; iconColor: Theme.accentText
        title: qsTr("모든 앱 보기")
        subtitle: qsTr("시작 메뉴에서 모든 앱을 누르면 나오는 모양")
        SDropdown {
            readonly property var styles: ["list", "grid"]
            model: [qsTr("시작 메뉴 안의 목록"), qsTr("전체 화면 그리드")]
            currentIndex: Math.max(0, styles.indexOf(ap.st.allapps || "list"))
            onActivated: (i) => {
                ap.st = Object.assign({}, ap.st, { allapps: styles[i] })
                win.call("sb.appearance.set_allapps", [styles[i]])
            }
        }
    }
    SHeader { text: qsTr("시각 효과") }
    SRow {
        key: "motion"; icon: "preferences-desktop-effects"; iconColor: Theme.accentText
        title: qsTr("애니메이션 효과")
        subtitle: qsTr("창을 열고 닫거나 최소화·최대화할 때의 움직임")
        SDropdown {
            readonly property var levels: ["on", "fast", "off"]
            model: [qsTr("켬"), qsTr("빠르게"), qsTr("끔")]
            currentIndex: Math.max(0, levels.indexOf(ap.st.motion || "on"))
            onActivated: (i) => {
                ap.st = Object.assign({}, ap.st, { motion: levels[i] })
                win.call("sb.appearance.set_motion", [levels[i]], function(r) { win.readMotion() })
            }
        }
    }
    SHeader { text: qsTr("관련 설정") }
    SRow { icon: "g:font"; title: qsTr("글꼴"); subtitle: qsTr("글꼴 및 크기"); chevron: true; onClicked: pg.navigate("fonts") }
    SRow { icon: "g:cursor"; title: qsTr("마우스 포인터"); subtitle: qsTr("포인터 모양 및 크기"); chevron: true; onClicked: pg.navigate("cursors") }
}
