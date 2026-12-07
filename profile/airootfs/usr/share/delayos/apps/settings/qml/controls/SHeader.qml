// 하는 일: 설정 앱 전용 묶음 제목이에요. 페이지 맨 위에 있으면 위 여백을 좁게, 아니면 넓게 잡아요.
// 부르는 곳: 설정 페이지 대부분 (qml/pages/*.qml).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "."

// Section header: 13 px Semibold, 32 px below the previous group, 12 px above its own.
// As the first visible item of a page it sits right under the title.
// The items before it are looked up once, when the page is complete (a binding on parent.children ran
// again for every item the page added while it was built); after that only their visible/height count.
SText {
    id: hdr
    role: "header"
    property var _before: []
    readonly property bool first: {
        var b = _before
        for (var i = 0; i < b.length; i++) {
            var c = b[i]
            if (c.itemAt !== undefined && c.count !== undefined) {     // a Repeater: its rows come and go
                for (var j = 0; j < c.count; j++) { var it = c.itemAt(j); if (it && it.visible && it.height > 0) return false }
            } else if (c.visible && c.height > 0) return false
        }
        return true
    }
    // 주의(성능): 이걸 바꾸면 느려져요 — 앞에 있는 항목은 여기서 한 번만 찾아 둬요. 매번 찾으면 페이지를 만드는 동안 항목이 늘 때마다 다시 계산해요.
    Component.onCompleted: {
        var p = parent, b = []
        // (rows a Repeater makes later are found through the Repeater)
        if (p) for (var i = 0; i < p.children.length && p.children[i] !== hdr; i++) b.push(p.children[i])
        _before = b
    }
    Layout.fillWidth: true
    Layout.topMargin: first ? 9 : 28
    Layout.bottomMargin: 8
}
