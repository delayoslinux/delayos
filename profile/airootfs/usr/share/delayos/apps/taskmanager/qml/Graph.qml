import QtQuick
import DelayUI

// History graph (60 samples): accent line with a soft accent fill; optional grid.
Canvas {
    id: g
    property var values: []
    property real maxValue: 100          // 0 = auto
    property bool grid: false
    property color lineColor: Theme.accent
    // optional second line (temperature over the usage graph): its own scale, no fill
    property var values2: []
    property real maxValue2: 100
    property color lineColor2: "#e8743b"
    renderStrategy: Canvas.Cooperative
    onValuesChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    // the colours are painted in: an accent or dark/light change kept the old ones until the next sample
    // (for good while 업데이트 속도 is 일시 중지)
    onLineColorChanged: requestPaint()
    onMaxValueChanged: requestPaint()
    onGridChanged: requestPaint()
    onValues2Changed: requestPaint()
    onLineColor2Changed: requestPaint()
    Connections { target: Theme; enabled: g.grid; function onDarkChanged() { g.requestPaint() } }
    onPaint: {
        const ctx = getContext("2d")
        ctx.reset()
        const w = width, h = height
        if (grid) {
            ctx.strokeStyle = Theme.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.06)
            ctx.lineWidth = 1
            // one stroke for the vertical lines and one for the horizontal ones (they were 18 strokes): lines of
            // one direction never overlap, and a crossing still gets both strokes, so the pixels are the same
            ctx.beginPath()
            for (let i = 1; i < 10; ++i) { const x = Math.round(w * i / 10) + 0.5; ctx.moveTo(x, 0); ctx.lineTo(x, h) }
            ctx.stroke()
            ctx.beginPath()
            for (let j = 1; j < 10; ++j) { const y = Math.round(h * j / 10) + 0.5; ctx.moveTo(0, y); ctx.lineTo(w, y) }
            ctx.stroke()
        }
        const v = values || []
        if (v.length >= 2) {
            // samples before the first one taken are null: the line starts where the data starts
            let i0 = 0
            while (i0 < v.length && (v[i0] === null || v[i0] === undefined)) ++i0
            if (v.length - i0 >= 2) {
                let mx = maxValue
                if (mx <= 0) { mx = 1; for (let i = i0; i < v.length; ++i) mx = Math.max(mx, v[i] * 1.15) }
                const step = w / (v.length - 1)
                ctx.beginPath()
                ctx.moveTo(i0 * step, h)
                for (let i = i0; i < v.length; ++i) ctx.lineTo(i * step, h - Math.min(1, v[i] / mx) * (h - 2) - 1)
                ctx.lineTo(w, h)
                ctx.closePath()
                ctx.fillStyle = Qt.rgba(lineColor.r, lineColor.g, lineColor.b, 0.22)
                ctx.fill()
                ctx.beginPath()
                for (let i = i0; i < v.length; ++i) {
                    const y = h - Math.min(1, v[i] / mx) * (h - 2) - 1
                    if (i === i0) ctx.moveTo(i * step, y); else ctx.lineTo(i * step, y)
                }
                ctx.strokeStyle = lineColor
                ctx.lineWidth = 1.5
                ctx.stroke()
            }
        }
        const t = values2 || []
        if (t.length < 2) return
        let k0 = 0
        while (k0 < t.length && (t[k0] === null || t[k0] === undefined)) ++k0
        if (t.length - k0 < 2) return
        const step2 = w / (t.length - 1), mx2 = maxValue2 > 0 ? maxValue2 : 100
        ctx.beginPath()
        for (let k = k0; k < t.length; ++k) {
            const y2 = h - Math.max(0, Math.min(1, t[k] / mx2)) * (h - 2) - 1
            if (k === k0) ctx.moveTo(k * step2, y2); else ctx.lineTo(k * step2, y2)
        }
        ctx.strokeStyle = lineColor2
        ctx.lineWidth = 1.5
        ctx.stroke()
    }
}
