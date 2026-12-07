// 하는 일: 외관 페이지예요 — 눈·빛 효과, 배경 그림, 테마(밝게/어둡게), 확대/축소.
// 부르는 곳: main.qml 의 페이지 Loader(files.look), 마법사 4단계(Wizard.qml).
import QtQuick
import QtQuick.Layouts
import QtQuick.Dialogs
import DelayUI
import DelaySys

// 외관 (this window only). Every effect is off by default and costs nothing while off: Backdrop.qml is
// not even loaded. The colours follow DelayOS (accent, light/dark); there is no separate window material.
Page {
    id: pg
    icon: "g:contrast"
    title: qsTr("외관")
    subtitle: qsTr("로블록스 런처 창을 꾸밉니다.")
    readonly property var zooms: [90, 100, 110, 125, 150]

    SHeader { text: qsTr("배경 및 UI") }
    SRow { icon: "g:sun"; title: qsTr("배경 눈 효과"); subtitle: qsTr("배경에 눈이 은은하게 내립니다")
        SToggle { checked: !!app.ui.snow; onToggled: function(on) { app.setUi("snow", on) } } }
    SRow { icon: "g:contrast"; title: qsTr("그러데이션 움직임"); subtitle: qsTr("강조색 빛이 마우스 포인터를 따라 움직입니다")
        SToggle { checked: !!app.ui.glow; onToggled: function(on) { app.setUi("glow", on) } } }
    SRow { icon: "g:swap"; title: qsTr("부드러운 스크롤"); subtitle: qsTr("마우스 휠 스크롤에 애니메이션을 적용합니다")
        SToggle { checked: !!app.ui.smooth; onToggled: function(on) { app.setUi("smooth", on) } } }
    SExpander {
        icon: "g:monitor"; title: qsTr("사용자 지정 배경"); subtitle: app.ui.bg ? app.ui.bg : qsTr("이미지 또는 GIF를 배경으로 씁니다")
        expanded: app.ui.bg !== ""
        trailing: [ RowLayout { spacing: 8
            SButton { text: qsTr("찾기"); onClicked: bgDlg.open() }
            SButton { visible: app.ui.bg !== ""; text: qsTr("없애기"); onClicked: app.setUi("bg", "") } } ]
        GridLayout {
            Layout.fillWidth: true; columns: 3; columnSpacing: 12; rowSpacing: 10
            SText { text: qsTr("불투명도") }
            SSlider { Layout.fillWidth: true; from: 0.1; to: 1; value: app.ui.bgOpacity; onCommitted: function(v) { app.setUi("bgOpacity", Math.round(v * 100) / 100) } }
            SText { text: Math.round(app.ui.bgOpacity * 100) + "%"; role: "sub" }
            SText { text: qsTr("어두운 오버레이") }
            SSlider { Layout.fillWidth: true; from: 0; to: 0.9; value: app.ui.bgDim; onCommitted: function(v) { app.setUi("bgDim", Math.round(v * 100) / 100) } }
            SText { text: Math.round(app.ui.bgDim * 100) + "%"; role: "sub" }
            SText { text: qsTr("모든 페이지에 표시") }
            Item { Layout.fillWidth: true; implicitHeight: 20 }
            SToggle { showLabel: false; checked: !!app.ui.bgEverywhere; onToggled: function(on) { app.setUi("bgEverywhere", on) } }
        }
    }

    SHeader { text: qsTr("창") }
    SRow { icon: "g:moon"; title: qsTr("테마"); subtitle: qsTr("시스템 = DelayOS 설정의 밝게/어둡게를 따릅니다")
        SDropdown { model: [qsTr("시스템"), qsTr("어둡게"), qsTr("밝게")]; currentIndex: ["system", "dark", "light"].indexOf(app.ui.theme || "system")
            onActivated: function(i) { app.setUi("theme", ["system", "dark", "light"][i]); app.applyTheme() } } }
    SRow { icon: "g:font"; title: qsTr("페이지 확대/축소"); subtitle: qsTr("런처 화면의 크기")
        SDropdown { model: pg.zooms.map(function(z) { return z + "%" }); currentIndex: Math.max(0, pg.zooms.indexOf(app.ui.zoom || 100))
            onActivated: function(i) { app.setUi("zoom", pg.zooms[i]) } } }

    FileDialog { id: bgDlg; title: qsTr("배경 이미지"); nameFilters: [qsTr("이미지 및 GIF (*.png *.jpg *.jpeg *.webp *.gif)")]
        onAccepted: app.setUi("bg", decodeURIComponent(selectedFile.toString().replace("file://", ""))) }
}
