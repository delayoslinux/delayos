// 하는 일: 설정 › Bluetooth 및 장치 › 마우스 및 터치패드 페이지예요. 포인터 속도, 스크롤, 탭 클릭을 바꿔요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 mouse 항목(file: "Mouse")을 보고 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// Bluetooth 및 장치 › 마우스 및 터치패드 (§8.2, [W 0:45])
SPage {
    id: pg
    property var st: ({})
    property bool ready: false
    function load() { win.call("sb.inputdev.state", [], function(r) { if (r && !r.error) { pg.st = r }; pg.ready = true }) }
    function set(tp, prop, v) { win.call("sb.inputdev.set_prop", [tp, prop, v]) }
    function refresh() { load() }

    // accel -1..1 <-> slider 0..1 ; scrollFactor 0.2..3 <-> 0..1
    // KWin이 쓰는 값(가속 -1~1, 스크롤 0.2~3)과 슬라이더 값(0~1)을 서로 바꾸는 계산이에요.
    function a2s(a) { return (a + 1) / 2 }
    function s2a(s) { return s * 2 - 1 }
    function f2s(f) { return Math.max(0, Math.min(1, (f - 0.2) / 2.8)) }
    function s2f(s) { return 0.2 + s * 2.8 }

    SHeader { text: qsTr("마우스") }
    SRow {
        key: "m-primary"; icon: "input-mouse"
        title: qsTr("기본 마우스 버튼"); subtitle: qsTr("선택하고 여는 데 쓰는 버튼")
        enabled: pg.st.hasMouse !== false
        SDropdown {
            model: [qsTr("왼쪽"), qsTr("오른쪽")]
            currentIndex: pg.st.mouse && pg.st.mouse.leftHanded ? 1 : 0
            onActivated: (i) => pg.set(false, "leftHanded", i === 1)
        }
    }
    SRow {
        key: "m-speed"; icon: "edit-select"
        title: qsTr("마우스 포인터 속도")
        enabled: pg.st.hasMouse !== false
        SSlider { value: pg.st.mouse ? pg.a2s(pg.st.mouse.accel) : 0.5; onCommitted: (v) => pg.set(false, "pointerAcceleration", pg.s2a(v)) }
    }
    // flat acceleration profile (libinput): the pointer moves exactly as far as the mouse does, like raw input in
    // games; game mode turns it on by itself while it runs (gaming.conf mouse_flat=0 stops that)
    SRow {
        key: "m-flat"; icon: "g:gamepad"
        title: qsTr("게이밍 (원시 입력)"); subtitle: qsTr("포인터 가속을 끄고 마우스를 움직인 만큼만 커서가 움직입니다")
        enabled: pg.st.hasMouse !== false && !!pg.st.mouse && pg.st.mouse.flatSupported
        SToggle { id: flatSw; checked: pg.st.mouse ? !!pg.st.mouse.flat : false
            onToggled: (on) => win.call("sb.inputdev.set_flat", [on], function() {
                win.call("sb.inputdev.state", [], function(s) { if (s && !s.error) pg.st = s; flatSw.sync() }) }) }
    }
    SRow {
        key: "m-scroll"; icon: "transform-move-vertical"
        title: qsTr("스크롤 속도"); subtitle: qsTr("마우스 휠을 한 번 돌릴 때 움직이는 거리")
        enabled: pg.st.hasMouse !== false
        SSlider { value: pg.st.mouse ? pg.f2s(pg.st.mouse.scroll) : 0.29; onCommitted: (v) => pg.set(false, "scrollFactor", pg.s2f(v)) }
    }
    SRow {
        key: "m-natural"; icon: "g:swap"
        title: qsTr("스크롤 방향 반대로"); subtitle: qsTr("터치패드처럼 휠을 돌리는 방향으로 페이지가 움직입니다")
        enabled: pg.st.hasMouse !== false
        SToggle { checked: pg.st.mouse ? pg.st.mouse.natural : false; onToggled: (on) => pg.set(false, "naturalScroll", on) }
    }
    SRow {
        key: "m-middle"; icon: "input-mouse"
        title: qsTr("가운데 클릭 에뮬레이션"); subtitle: qsTr("왼쪽과 오른쪽 버튼을 함께 누르면 가운데 클릭이 됩니다")
        enabled: pg.st.hasMouse !== false && !!pg.st.mouse && pg.st.mouse.middleSupported
        SToggle { checked: pg.st.mouse ? !!pg.st.mouse.middle : false; onToggled: (on) => pg.set(false, "middleEmulation", on) }
    }

    SHeader { text: qsTr("터치패드") }
    SText { visible: pg.ready && !pg.st.hasTouchpad; text: qsTr("이 PC에서 터치패드를 찾지 못했습니다."); role: "sub"; Layout.bottomMargin: 4 }
    SRow {
        key: "t-tap"; icon: "input-touchpad"
        title: qsTr("탭하여 클릭"); subtitle: qsTr("한 손가락으로 탭하면 클릭, 두 손가락으로 탭하면 오른쪽 클릭")
        enabled: !!pg.st.hasTouchpad
        SToggle { checked: pg.st.touchpad ? pg.st.touchpad.tap : true; onToggled: (on) => pg.set(true, "tapToClick", on) }
    }
    SRow {
        key: "t-speed"; icon: "edit-select"
        title: qsTr("커서 속도")
        enabled: !!pg.st.hasTouchpad
        SSlider { value: pg.st.touchpad ? pg.a2s(pg.st.touchpad.accel) : 0.5; onCommitted: (v) => pg.set(true, "pointerAcceleration", pg.s2a(v)) }
    }
    SRow {
        key: "t-natural"; icon: "transform-move-vertical"
        title: qsTr("스크롤 방향"); subtitle: qsTr("두 손가락으로 스크롤")
        enabled: !!pg.st.hasTouchpad
        SDropdown {
            implicitWidth: 236
            model: [qsTr("아래로 움직이면 아래로 스크롤"), qsTr("아래로 움직이면 위로 스크롤")]
            currentIndex: pg.st.touchpad && pg.st.touchpad.natural ? 1 : 0
            onActivated: (i) => pg.set(true, "naturalScroll", i === 1)
        }
    }
    SRow {
        key: "t-scroll"; icon: "transform-move-vertical"
        title: qsTr("스크롤 속도")
        enabled: !!pg.st.hasTouchpad
        SSlider { value: pg.st.touchpad ? pg.f2s(pg.st.touchpad.scroll) : 0.29; onCommitted: (v) => pg.set(true, "scrollFactor", pg.s2f(v)) }
    }
    SRow {
        key: "t-dwt"; icon: "input-keyboard"
        title: qsTr("입력하는 동안 터치패드 끄기"); subtitle: qsTr("타자를 칠 때 손바닥이 닿아 커서가 움직이지 않게 합니다")
        enabled: !!pg.st.hasTouchpad && !!pg.st.touchpad && pg.st.touchpad.dwtSupported
        SToggle { checked: pg.st.touchpad ? !!pg.st.touchpad.dwt : true; onToggled: (on) => pg.set(true, "disableWhileTyping", on) }
    }

    SHeader { text: qsTr("관련 설정") }
    SRow { icon: "input-keyboard"; title: qsTr("키 매핑"); subtitle: qsTr("키보드와 마우스로 Android 게임 플레이"); chevron: true; onClicked: pg.navigate("keymapping") }
    // every libinput option of KDE's mouse window is on this page now; only the pointer look is its own window
    SRow { icon: "g:cursor"; title: qsTr("마우스 포인터 모양"); subtitle: qsTr("포인터 모양 및 크기"); chevron: true; onClicked: sys.detach(["kcmshell6", "kcm_cursortheme"]) }
}
