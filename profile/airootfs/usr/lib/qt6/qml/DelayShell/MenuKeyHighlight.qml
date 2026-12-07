// 하는 일: 메뉴에서 ↑/↓ 키로 고른 줄을 표시해요. 알약 모양 하나가 줄 사이를 미끄러져 움직여요.
// 부르는 곳: DelayShell/PowerMenu.qml, plasmoids/org.delayos.winx/contents/ui/main.qml.
import QtQuick
import DelayUI
import "MenuNav.js" as MenuNav

// Keyboard highlight of a glass menu (Win+X, power menu): one pill under the MenuItem rows of `col` that
// slides to the row ↑/↓ moved to (translation of y only; the height snaps). It appears on the row at once
// the first time and fades when the keys are no longer used (the pointer takes over).
Rectangle {
    id: hl
    property Item col
    property Item row: null
    // call after MenuNav.move / reset
    function sync() {
        const r = MenuNav.rows(col), i = MenuNav.current(col)
        const was = row
        row = i >= 0 ? r[i] : null
        slide.enabled = was !== null && row !== null && Theme.motion > 0
        if (row) { y = col.y + row.y; height = row.height }
    }
    x: col ? col.x + 4 : 0
    width: col ? col.width - 8 : 0
    radius: Theme.rSm
    color: Theme.hoverStrong
    opacity: row ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: hl.row ? 0 : Theme.fastMs; easing.type: Easing.OutCubic } }
    Behavior on y { id: slide; enabled: false
        NumberAnimation { duration: Theme.slideMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeOut } }
}