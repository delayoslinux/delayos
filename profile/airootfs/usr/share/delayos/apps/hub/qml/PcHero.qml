import QtQuick
import DelayUI
import DelaySys

// The PC picture of 홈. assets/main.jpg is the 3D model rendered once (previews/hub3d.js, __hubRender); the app
// draws no 3D. What moves is cheap: four callouts with the live values, a soft breathing glow, and on hover the
// glow outline of the part under the pointer (assets/glow-<part>.png) with its details. Which part is under the
// pointer comes from assets/ids.rle, a map of the picture in 4 px cells (one hex digit per cell, run-length coded).
Rectangle {
    id: hero
    property var home: null                       // HomePage (live values, status)
    height: Math.max(380, Math.min(width * 0.5, 560))
    radius: Theme.rLg
    color: "#03050b"
    clip: true

    readonly property string assets: Qt.resolvedUrl("../assets/")
    property var meta: null
    property var rows: []                          // decoded part map: one string per cell row
    property string hoverKey: ""
    property point mouse: Qt.point(0, 0)

    function localPath(u) {                        // file:///usr/... -> /usr/...;  file:///C:/... -> C:/...
        var s = u.toString()
        return /^file:\/\/\/[A-Za-z]:/.test(s) ? s.substr(8) : s.replace(/^file:\/\//, "")
    }
    Component.onCompleted: {
        try { meta = JSON.parse(sys.readFile(localPath(assets + "meta.json"))) } catch (e) { meta = null }
        var t = sys.readFile(localPath(assets + "ids.rle")), out = []
        var lines = t.split("\n")
        for (var i = 0; i < lines.length; i++) {
            if (!lines[i]) continue
            var parts = lines[i].split(","), s = ""
            for (var j = 0; j < parts.length; j++) s += parts[j].charAt(0).repeat(parseInt(parts[j].substr(1)))
            out.push(s)
        }
        rows = out
    }

    // picture placement (PreserveAspectCrop, kept to the right so the text on the left has room)
    readonly property real iw: meta ? meta.w : 1920
    readonly property real ih: meta ? meta.h : 1080
    readonly property real sc: Math.max(width / iw, height / ih)
    readonly property real ox: width - iw * sc
    readonly property real oy: (height - ih * sc) / 2
    function px(u) { return ox + u * iw * sc }
    function py(v) { return oy + v * ih * sc }

    Image {
        id: pic
        x: hero.ox; y: hero.oy; width: hero.iw * hero.sc; height: hero.ih * hero.sc
        source: hero.assets + "main.jpg"
        sourceSize.width: Math.min(1920, Math.ceil(width * Screen.devicePixelRatio))
        asynchronous: true; cache: true; smooth: true; mipmap: false
    }
    // breathing light over the case (one rectangle with a radial look: a gradient image would be another file)
    Rectangle {
        x: hero.px(0.42); y: hero.py(0.78); width: hero.iw * hero.sc * 0.34; height: hero.ih * hero.sc * 0.2; radius: height / 2
        color: Qt.rgba(0.30, 0.42, 1.0, 0.16)
        SequentialAnimation on opacity { running: hero.visible && Theme.motion > 0; loops: Animation.Infinite
            NumberAnimation { to: 0.35; duration: 2600; easing.type: Easing.InOutSine } NumberAnimation { to: 1; duration: 2600; easing.type: Easing.InOutSine } }
    }
    // left shade so the text reads
    Rectangle {
        anchors.fill: parent
        gradient: Gradient { orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Qt.rgba(0.01, 0.02, 0.05, 0.92) } GradientStop { position: 0.42; color: Qt.rgba(0.01, 0.02, 0.05, 0.35) }
            GradientStop { position: 0.62; color: "transparent" } }
    }
    // glow outline of the part under the pointer
    Image {
        id: glow
        readonly property var p: hero.meta && hero.hoverKey && hero.meta.parts[hero.hoverKey] ? hero.meta.parts[hero.hoverKey] : null
        visible: opacity > 0
        opacity: p ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.fastMs } }
        x: p ? hero.px(p.x) : 0; y: p ? hero.py(p.y) : 0
        width: p ? p.w * hero.iw * hero.sc : 0; height: p ? p.h * hero.ih * hero.sc : 0
        source: hero.hoverKey && hero.hoverKey !== "case" ? hero.assets + "glow-" + hero.hoverKey + ".png" : ""
        asynchronous: true; smooth: true
    }

    // ---- title ----
    Column {
        x: 32; y: 30; width: hero.width * 0.42; spacing: 8
        Row { spacing: 8
            Rectangle { width: 8; height: 8; radius: 4; color: "#3DDC97"; anchors.verticalCenter: parent.verticalCenter }
            Text { text: "DELAYOS"; color: "#9fb2ff"; font.pixelSize: 12; font.letterSpacing: 3; font.weight: Font.DemiBold; font.family: Theme.font } }
        Text { width: parent.width; wrapMode: Text.Wrap; color: "white"; font.pixelSize: 30; font.weight: Font.Bold; font.family: Theme.font
               text: hero.home && hero.home.chk && hero.home.chk.items.some(function(i) { return i.warn }) ? qsTr("확인할 게 조금 있어요") : qsTr("이 PC는 잘 돌아가고 있어요") }
        Text { width: parent.width; wrapMode: Text.Wrap; color: "#aab6d8"; font.pixelSize: 13; font.family: Theme.font
               text: qsTr("부품에 마우스를 올리면 온도·클럭·사용량을 자세히 보여 줘요") }
    }

    // ---- callouts: label -> dashed line -> dot on the part ----
    readonly property var gpu: home ? home.gpu : null
    readonly property var lv: home ? home.live : null
    function coolerFan() {
        if (!lv || !lv.fans) return null
        var f = lv.fans.filter(function(x) { return /pump|aio|cpu/i.test(x.label) })
        return f.length ? f[0] : (lv.fans.length ? lv.fans[0] : null)
    }
    readonly property var calls: [
        { k: "cpu", side: 0, top: 0.42, t: "CPU · " + (hub.ov ? hub.ov.cpu : ""), v: lv && lv.cpu.temp ? Math.round(lv.cpu.temp) + "°" : "-",
          s: lv ? (lv.cpu.mhz / 1000).toFixed(2) + " GHz" : "" },
        { k: "ram", side: 0, top: 0.64, t: qsTr("메모리") + (hub.ov && hub.ov.ramText.indexOf("DDR") >= 0 ? " · " + hub.ov.ramText.split(" ").pop() : ""),
          v: lv ? (lv.mem.used / 1073741824).toFixed(1) + " GB" : "-", s: lv ? Math.round(100 * lv.mem.used / lv.mem.total) + "%" : "" },
        { k: "cooler", side: 1, top: 0.2, t: qsTr("쿨러"), v: coolerFan() ? hub.fmtNum(coolerFan().rpm) : "-", s: coolerFan() ? "RPM · " + coolerFan().label : qsTr("팬 센서 없음") },
        { k: "gpu", side: 1, top: 0.62, t: "GPU · " + (gpu ? gpu.name : ""), v: gpu && gpu.temp ? Math.round(gpu.temp) + "°" : "-", s: gpu && gpu.power ? Math.round(gpu.power) + " W" : "" }
    ]
    Canvas {
        id: lines
        anchors.fill: parent
        renderStrategy: Canvas.Cooperative
        onWidthChanged: requestPaint(); onHeightChanged: requestPaint()
        Connections { target: hero; function onMetaChanged() { lines.requestPaint() } }
        onPaint: {
            var c = getContext("2d"); c.reset()
            if (!hero.meta) return
            c.setLineDash([4, 3]); c.lineWidth = 1.2; c.strokeStyle = "rgba(156,194,255,0.8)"
            for (var i = 0; i < labels.count; i++) {
                var L = labels.itemAt(i), a = hero.meta.anchors[hero.calls[i].k]
                if (!L || !a) continue
                var lx = hero.calls[i].side === 0 ? L.x + L.width : L.x, ly = L.y + L.height / 2
                c.beginPath(); c.moveTo(lx, ly); c.lineTo(hero.px(a[0]), hero.py(a[1])); c.stroke()
            }
        }
    }
    Repeater {
        id: dots
        model: hero.meta ? hero.calls : []
        Item {
            readonly property var a: hero.meta.anchors[modelData.k]
            x: hero.px(a[0]) - 12; y: hero.py(a[1]) - 12; width: 24; height: 24
            Rectangle { anchors.centerIn: parent; width: 22; height: 22; radius: 11; color: "transparent"; border.width: 1.5; border.color: "#4D6BFE"
                SequentialAnimation on scale { running: hero.visible && Theme.motion > 0; loops: Animation.Infinite
                    NumberAnimation { from: 0.5; to: 1.3; duration: 1800; easing.type: Easing.OutCubic } }
                SequentialAnimation on opacity { running: hero.visible && Theme.motion > 0; loops: Animation.Infinite
                    NumberAnimation { from: 0.9; to: 0; duration: 1800; easing.type: Easing.OutCubic } } }
            Rectangle { anchors.centerIn: parent; width: 10; height: 10; radius: 5; color: "#4D6BFE"; border.width: 1.5; border.color: "white" }
        }
    }
    Repeater {
        id: labels
        model: hero.calls
        Rectangle {
            readonly property bool hov: hero.hoverKey === modelData.k
            x: modelData.side === 0 ? Math.max(24, hero.width * 0.03) : hero.width - width - Math.max(24, hero.width * 0.03)
            y: hero.height * modelData.top
            width: Math.max(150, lcol.implicitWidth + 26); height: lcol.implicitHeight + 18
            radius: 12
            color: hov ? Qt.rgba(0.19, 0.27, 0.62, 0.85) : Qt.rgba(0.06, 0.09, 0.2, 0.78)
            border.width: 1; border.color: hov ? "#7d93ff" : Qt.rgba(0.49, 0.58, 1, 0.35)
            onXChanged: lines.requestPaint(); onYChanged: lines.requestPaint(); onWidthChanged: lines.requestPaint()
            Column {
                id: lcol; x: 13; y: 9; spacing: 1
                Text { text: modelData.t; color: "#9fb2ff"; font.pixelSize: 11; font.family: Theme.font; elide: Text.ElideRight; width: Math.min(implicitWidth, 220) }
                Row { spacing: 8
                    Text { text: modelData.v; color: "white"; font.pixelSize: 22; font.weight: Font.Bold; font.family: Theme.font }
                    Text { text: modelData.s; color: "#8d9bc4"; font.pixelSize: 11; font.family: Theme.font; anchors.baseline: parent.children[0].baseline } }
            }
        }
    }

    // ---- hover: which part is under the pointer ----
    function partAt(mx, my) {
        if (!meta || !rows.length) return ""
        var cx = Math.floor((mx - ox) / sc / meta.cell), cy = Math.floor((my - oy) / sc / meta.cell)
        if (cy < 0 || cy >= rows.length || cx < 0 || cx >= rows[cy].length) return ""
        var id = parseInt(rows[cy].charAt(cx), 16)
        return id > 0 ? meta.keys[id - 1] : ""
    }
    MouseArea {
        id: hov
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.NoButton
        cursorShape: hero.hoverKey ? Qt.PointingHandCursor : Qt.ArrowCursor
        onPositionChanged: (m) => { hero.mouse = Qt.point(m.x, m.y); hero.hoverKey = hero.partAt(m.x, m.y) }
        onExited: hero.hoverKey = ""
    }
    PartTip {
        id: tip
        visible: opacity > 0
        opacity: hero.hoverKey ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.fastMs } }
        key: hero.hoverKey
        home: hero.home
        x: Math.max(8, hero.mouse.x + 22 + width > hero.width - 8 ? hero.mouse.x - width - 22 : hero.mouse.x + 22)
        y: Math.max(8, Math.min(hero.mouse.y - 30, hero.height - height - 8))
    }
}
