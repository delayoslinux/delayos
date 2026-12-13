// 하는 일: 같은 자리의 내용이 바뀔 때(상태 카드, 시계, 새 사진) 툭 바뀌지 않고 살짝 흐렸다가 또렷해지게 해요.
// 부르는 곳: settings/qml/main.qml (프로필 사진), 설정 페이지 Accounts, Network, Time, Update (qml/pages/).
import QtQuick
import DelayUI

// Content replaced in place (a status card after a check, the clock card after a zone change, a new
// picture): it used to change from one frame to the next. When `value` changes, `target` (an item whose
// opacity is not bound to anything else) shows the new content at once at 40 % and fades up
// (Theme.swapMs); with `shift` (a Translate of the target) it also rises 4 px. Not for the value the page
// starts with (armed after the first frame) and not while the target is hidden. Off with Theme.motion 0.
//   ColumnLayout { id: info; transform: Translate { id: infoShift } ... }
//   SSwapIn { target: info; shift: infoShift; value: pg.st.timezone }
QtObject {
    id: s
    property Item target: null
    property Translate shift: null
    property var value
    property real fromOpacity: 0.4
    property real rise: 4
    property bool _armed: false
    // 처음 값에는 움직이지 않도록, 만들어진 바로 다음에야 켜져요(_armed).
    Component.onCompleted: Qt.callLater(function() { s._armed = true })
    onValueChanged: play()
    function play() {
        if (!s.target || !s._armed || Theme.motion <= 0 || !s.target.visible)
            return
        fadeAnim.stop(); riseAnim.stop()
        s.target.opacity = s.fromOpacity
        Theme.startAfterFrame(s.target, fadeAnim)       // (moves from the next frame: started here it held up the first one)
        if (s.shift) { s.shift.y = s.rise; Theme.startAfterFrame(s.target, riseAnim) }
    }
    property NumberAnimation _fade: NumberAnimation { id: fadeAnim; target: s.target; property: "opacity"; to: 1; duration: Theme.swapMs; easing.type: Easing.OutCubic }
    property NumberAnimation _rise: NumberAnimation { id: riseAnim; target: s.shift; property: "y"; to: 0; duration: Theme.swapMs; easing.type: Easing.OutCubic }
}
