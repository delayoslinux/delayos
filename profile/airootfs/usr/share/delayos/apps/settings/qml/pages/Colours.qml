// 하는 일: 설정 › 개인 설정 › 색 페이지예요. 라이트/다크 모드와 강조색을 골라요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 colours 항목(file: "Colours")을 보고 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../components"
import "../controls"

// 개인 설정 › 색 [W 0:42, 6:01–6:09]
SPage {
    id: pg
    Appearance { id: ap }
    function refresh() { ap.load() }
    property int hover: -1
    readonly property int curIdx: {
        var a = ("" + ap.st.accent).toUpperCase()
        for (var i = 0; i < Theme.accents.length; i++) if (Theme.accents[i].color.toUpperCase() === a) return i
        for (i = 0; i < Theme.accents.length; i++) if (Theme.accents[i].name === ap.st.accentName) return i
        for (i = 0; i < Theme.accents.length; i++) if (Theme.accents[i].name === "블루") return i
        return 0
    }
    readonly property color shown: hover >= 0 ? Theme.accents[hover].color : Theme.accent
    readonly property string curName: Theme.accents[curIdx].name
    readonly property var modes: ["light", "dark", "auto"]

    // 색을 화면에 먼저 바꾸고(Theme.accent) 그다음 백엔드에 저장을 맡겨요. 그래서 누르자마자 바뀌어 보여요.
    function apply(i) {
        var a = Theme.accents[i]
        ap.st = Object.assign({}, ap.st, { accent: a.color, accentName: a.name })
        Theme.accent = a.color
        win.call("sb.appearance.set_accent", [a.color, a.name])
    }

    SRow {
        key: "mode"; icon: "g:contrast"; iconColor: Theme.accentText
        title: qsTr("모드 선택"); subtitle: qsTr("DelayOS와 앱의 색을 바꿉니다")
        SDropdown {
            model: [qsTr("라이트"), qsTr("다크"), qsTr("자동(일몰)")]
            currentIndex: Math.max(0, pg.modes.indexOf(ap.st.mode))
            onActivated: (i) => {
                var m = pg.modes[i]
                ap.st = Object.assign({}, ap.st, { mode: m })
                Theme.dark = (m === "dark") || (m === "auto" && (new Date().getHours() < 7 || new Date().getHours() >= 18))
                win.call("sb.appearance.set_mode", [m])
            }
        }
    }
    SExpander {
        key: "accent"
        icon: win.navIcon("personalisation"); iconColor: "transparent"
        title: qsTr("강조색")
        subtitle: ap.accentLabel(pg.curName) + qsTr(". 버튼, 스위치, 선택 및 포커스에 사용됩니다.")
        expanded: true
        bodyPadding: 22
        trailing: Rectangle { width: 20; height: 20; radius: Theme.rXs; color: pg.shown }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 40; Layout.rightMargin: 14; Layout.bottomMargin: 2
            spacing: 24
            ColumnLayout {
                spacing: 12
                Layout.alignment: Qt.AlignTop
                SText { text: qsTr("DelayOS 색"); font.pixelSize: 13 }
                Grid {
                    columns: 6
                    spacing: 14
                    Repeater {
                        model: Theme.accents
                        Rectangle {
                            width: 40; height: 40; radius: Theme.rSm
                            color: modelData.color
                            readonly property bool cur: index === pg.curIdx
                            border.width: cur ? 2 : 0
                            border.color: Theme.dark ? "white" : "#1B1B1F"
                            scale: sma.containsMouse && !cur ? 1.06 : 1
                            Behavior on scale { NumberAnimation { duration: (Theme.ms ? Theme.ms(80) : 80) } }
                            Rectangle { visible: parent.cur; anchors.fill: parent; anchors.margins: 2; radius: Theme.rXs; color: "transparent"; border.width: 2; border.color: Theme.card }
                            SIcon { visible: parent.cur; anchors.centerIn: parent; name: "g:check"; size: 16; tint: Qt.color(modelData.color).hslLightness > 0.62 ? "#1A1A1A" : "#FFFFFF" }
                            MouseArea {
                                id: sma; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, sma)
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onEntered: pg.hover = index
                                onExited: if (pg.hover === index) pg.hover = -1
                                onClicked: { pg.hover = -1; pg.apply(index) }
                            }
                        }
                    }
                }
                SText {
                    Layout.topMargin: 2
                    role: "sub"; font.pixelSize: 12
                    text: pg.hover >= 0 && pg.hover !== pg.curIdx ? ap.accentLabel(Theme.accents[pg.hover].name) + qsTr(". 클릭하면 사용합니다.") : ap.accentLabel(pg.curName) + qsTr(" (현재)")
                }
            }
            Item { Layout.fillWidth: true }
            ColumnLayout {
                spacing: 12
                Layout.alignment: Qt.AlignTop
                SText { text: qsTr("미리 보기"); font.pixelSize: 13 }
                PreviewThumb { width: 220; height: 134; bg: Theme.card; wallpaper: ap.thumb(ap.cur, Theme.dark); dark: Theme.dark; accent: pg.shown; taskbar: ap.st.layout === "taskbar" }
            }
        }
    }

    SHeader { text: qsTr("관련 설정") }
    SRow { icon: "insert-image"; iconColor: Theme.accentText; title: qsTr("배경"); subtitle: qsTr("바탕 화면 배경 화면"); chevron: true; onClicked: pg.navigate("background") }
    SRow { icon: "g:moon"; iconColor: Theme.accentText; title: qsTr("야간 모드"); subtitle: qsTr("저녁에 화면 색을 따뜻하게"); chevron: true; onClicked: pg.navigate("display#d-night") }
}
