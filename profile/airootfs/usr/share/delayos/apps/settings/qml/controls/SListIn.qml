// 하는 일: 나중에 도착한 목록의 줄(장치, 네트워크 등)이 한꺼번에 툭 나타나지 않고 차례로 부드럽게 올라오게 해요.
// 부르는 곳: 설정 페이지 AppSupport, Bluetooth, Display, Installed, KeyMapping, Network, Recovery, Startup, Storage, Time, Update.
import QtQuick
import DelayUI

// Rows of a Repeater that arrive after the page is up (a list the backend answers later: devices, networks,
// snapshots, storage categories): they used to pop in all at once. Now each new row is drawn at once at 35 %
// and 6 px low and fades up into place (Theme.listMs), the rows Theme.staggerMs apart (at most 8 steps).
// Only when the list was empty before (the first answer, or a list that had been cleared): a reload that
// builds the same rows again does not flash. Opacity and a translation only (no relayout); the animation of a
// row is made when the row arrives and removed when it ends, nothing per row otherwise. Rows after `maxRows`
// (below the fold) appear at once. Off with Theme.motion 0 (instant in 게이밍 / 최소, shorter in 절전).
// The row's opacity follows `enabled` again afterwards (1 / 0.5, as SRow does).
//   Repeater { id: devRep; model: pg.st.devices; SRow { ... } }
//   SListIn { repeater: devRep }
QtObject {
    id: s
    property Repeater repeater: null
    property int maxRows: 12
    property real fromOpacity: 0.35
    property real rise: 6
    property int _settled: 0             // rows after the last change, once the Repeater has finished it
    property bool _queued: false
    // 목록이 비어 있다가 채워질 때만 움직여요. _settled가 0이면 "비어 있었다"는 뜻이에요.
    function _settle() { s._queued = false; s._settled = s.repeater ? s.repeater.count : 0 }
    function _queue() { if (!s._queued) { s._queued = true; Qt.callLater(s._settle) } }

    property Connections _watch: Connections {
        target: s.repeater
        function onItemAdded(index, item) {
            if (s._settled === 0 && index < s.maxRows && Theme.motion > 0 && item)
                s._rowIn.createObject(item, { row: item, delay: Math.min(index, 8) * Theme.staggerMs })
            s._queue()
        }
        function onItemRemoved(index, item) { s._queue() }
    }

    property Component _rowIn: Component {
        SequentialAnimation {
            id: a
            property Item row: null
            property int delay: 0
            property Translate shift: Translate { y: s.rise }
            function finish() {
                var r = a.row
                if (r) {
                    if (r.transform.length === 1 && r.transform[0] === a.shift) r.transform = []
                    r.opacity = Qt.binding(function() { return r.enabled ? 1 : 0.5 })
                }
                a.destroy()
            }
            PauseAnimation { duration: a.delay }
            ParallelAnimation {
                NumberAnimation { target: a.row; property: "opacity"; to: a.row && !a.row.enabled ? 0.5 : 1; duration: Theme.listMs; easing.type: Easing.OutCubic }
                NumberAnimation { target: a.shift; property: "y"; to: 0; duration: Theme.listMs; easing.type: Easing.OutCubic }
            }
            ScriptAction { script: a.finish() }
            Component.onCompleted: {
                if (!a.row) { a.destroy(); return }
                a.row.opacity = s.fromOpacity * (a.row.enabled ? 1 : 0.5)
                if (a.row.transform.length === 0) a.row.transform = [a.shift]
                a.start()
            }
        }
    }
}
