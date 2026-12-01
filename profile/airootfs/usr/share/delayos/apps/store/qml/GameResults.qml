import QtQuick
import DelayUI
import DelaySys

// Games in the Store's search results (storegames.search): Korean names and nicknames (발로란트, 배그, 롤 ...).
Column {
    id: gr
    property string query: ""
    property var res: []
    readonly property int count: res.length
    visible: count > 0
    spacing: 10
    // swap: another query's games fade up in place (swapMs); the refresh after a catalog reload does not move
    function load(swap) {
        var q = query
        win.call("storegames.search", [q], function(r) {
            if (q !== gr.query) return
            var v = Array.isArray(r) ? r : []
            if (win.same(v, gr.res)) return
            gr.res = v
            if (swap) resIn.play()
        })
    }
    SAppear { id: resIn; target: gr }
    onQueryChanged: load(true)
    Component.onCompleted: load()
    Connections { target: gstore; function onCatChanged() { gr.load() } }
    SText { text: "게임"; font.pixelSize: 17; font.weight: Font.DemiBold }
    Flow {
        width: parent.width; spacing: 12
        Repeater { model: gr.res; GameCard { game: modelData; width: Math.floor((gr.width - 36 - 6) / 4); onOpen: gstore.open(modelData) } }
    }
    Item { width: 1; height: 4 }
}
