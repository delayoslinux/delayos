// 하는 일: 메뉴를 키보드로 쓰게 해 주는 함수들이에요 (↑/↓ 이동, Enter 실행, 표시 지우기).
// 부르는 곳: DelayShell/PowerMenu.qml, DelayShell/MenuKeyHighlight.qml, plasmoids/org.delayos.winx/contents/ui/main.qml.
.pragma library
// Keyboard use of a glass menu (Win+X, power menu): ↑/↓ move a highlight over the visible MenuItem rows of a
// Column (separators skipped, wrapping), Enter/Space runs the highlighted row. Only Esc worked before.

function rows(col) {
    const out = []
    for (let i = 0; i < col.children.length; i++) {
        const c = col.children[i]
        if (c.visible && c.separator === false)
            out.push(c)
    }
    return out
}
function current(col) {
    const r = rows(col)
    for (let i = 0; i < r.length; i++)
        if (r[i].keyHighlight)
            return i
    return -1
}
function move(col, d) {
    const r = rows(col)
    if (!r.length)
        return
    const i = current(col)
    const n = i < 0 ? (d > 0 ? 0 : r.length - 1) : (i + d + r.length) % r.length
    for (let k = 0; k < r.length; k++)
        r[k].keyHighlight = (k === n)
}
function trigger(col) {
    const i = current(col)
    if (i < 0)
        return false
    rows(col)[i].triggered()
    return true
}
function reset(col) {
    const r = rows(col)
    for (let k = 0; k < r.length; k++)
        r[k].keyHighlight = false
}
