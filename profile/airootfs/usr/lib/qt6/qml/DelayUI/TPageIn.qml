import QtQuick
import DelayUI

// Page transition for pages that are shown and hidden (kept pages, Loaders):
//   Loader { id: home; visible: win.view === "home"; ...; TPageIn { target: home } }
// Every time the page becomes visible again it fades in from `fromOpacity` (Theme.pageMs, ease-out);
// `fromScale` (default 1: no scale) grows it too. A whole page drawn scaled in its first frame cost the CPU
// scene graph 1.5-2 ms on that frame (DelayStrap, measured round 3), so pages fade only. The page is
// complete and already mostly opaque in the first frame after the click: only opacity (and scale) move
// (scene-graph properties, no relayout). Off with Theme.motion 0.
// The page that is visible when the window is built does not animate (the window itself does).
QtObject {
    id: p
    property Item target: null
    property real fromOpacity: 0.35
    property real fromScale: 1
    property bool _armed: false

    Component.onCompleted: Qt.callLater(function() { p._armed = true })
    function play() {
        if (!target || !_armed || Theme.motion <= 0)
            return
        anim.stop()
        target.opacity = fromOpacity
        target.scale = fromScale
        Theme.startAfterFrame(target, anim)     // (moves from the next frame: started here it held up the first one)
    }
    property Connections _watch: Connections {
        target: p.target
        function onVisibleChanged() { if (p.target.visible) p.play() }
    }
    property ParallelAnimation _anim: ParallelAnimation {
        id: anim
        NumberAnimation { target: p.target; property: "opacity"; to: 1; duration: Theme.pageMs; easing.type: Easing.OutCubic }
        NumberAnimation { target: p.target; property: "scale"; to: 1; duration: Theme.pageMs; easing.type: Easing.OutCubic }
    }
}
