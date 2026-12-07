// 하는 일: 화면 조각이 나타날 때 살짝 올라오며 또렷해지는 등장 애니메이션이에요.
// 부르는 곳: delaystrap과 store의 QML, DelaySys/SDialog.qml.
import QtQuick
import DelayUI

// Content that appears or is replaced in place: an answer that arrived after loading, a state that changed,
// a banner or a panel that opened (TPageIn is the same for whole pages that are shown again).
//   Column { id: list ... }
//   SAppear { id: listIn; target: list }          ...  listIn.play()
// It runs from `fromOpacity` (0.35: the new content is already there and readable in the first frame after
// the change) and optionally from `fromScale` and a vertical offset `dy` (moved through `shift`, a Translate
// of the target: the layout is never touched) to the rest state, ease-out, in `duration` (a Theme token;
// swapMs by default). Nothing runs with Theme.motion 0 (게이밍 / potato / 최소): the content is simply there.
// `prop` names the property to fade when the target's own opacity is bound (the Store's CardGrid: `fade`).
// `targets` animates several siblings together (the parts of a page that came with one answer).
QtObject {
    id: p
    property Item target: null
    property var targets: []
    property string prop: "opacity"
    property real fromOpacity: 0.35
    property real fromScale: 1
    property Translate shift: null
    property real dy: 0
    property int duration: Theme.swapMs
    readonly property var _all: p.targets.length ? p.targets : (p.target ? [p.target] : [])

    function play() {
        if (!_all.length || Theme.motion <= 0 || duration <= 0)
            return
        anim.stop()
        for (var i = 0; i < _all.length; i++) {
            _all[i][p.prop] = p.fromOpacity
            _all[i].scale = p.fromScale
        }
        if (p.shift) p.shift.y = p.dy
        // 주의(성능): 이걸 바꾸면 느려져요 — 애니메이션은 다음 프레임부터 시작해요. 바로 시작하면 첫 프레임이 늦어져요.
        Theme.startAfterFrame(_all[0], anim)    // (moves from the next frame: started here it held up the first one)
    }
    function stop() {          // (an animation that was cut stays where it was: set the rest state)
        anim.stop()
        for (var i = 0; i < _all.length; i++) {
            _all[i][p.prop] = 1
            _all[i].scale = 1
        }
        if (p.shift) p.shift.y = 0
    }
    property Translate _none: Translate {}
    property ParallelAnimation _anim: ParallelAnimation {
        id: anim
        NumberAnimation { targets: p._all; property: p.prop; to: 1; duration: p.duration; easing.type: Easing.OutCubic }
        NumberAnimation { targets: p._all; property: "scale"; to: 1; duration: p.duration; easing.type: Easing.OutCubic }
        NumberAnimation { target: p.shift || p._none; property: "y"; to: 0; duration: p.duration; easing.type: Easing.OutCubic }
    }
}
