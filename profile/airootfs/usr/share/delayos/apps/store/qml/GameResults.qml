// 하는 일: 검색 결과 위쪽에 나오는 게임 묶음이에요.
// 부르는 곳: store/qml/main.qml (searchPage)
import QtQuick
import DelayUI
import DelaySys

// Games in the Store's search results (storegames.search): Korean names and nicknames (원신, 로아, 마크 ...; anti-cheat-blocked games are not in the catalog).
Column {
    id: gr
    property string query: ""
    property var res: []
    readonly property int count: res.length
    readonly property int cols: Math.max(2, Math.floor((width + 12) / 232))
    visible: count > 0
    spacing: 10
    // swap: another query's games fade up in place (swapMs); the refresh after a catalog reload does not move
    // 어려운 부분: 늦게 온 답은 버려요 (그사이 검색어가 바뀌었으면 맞지 않는 답이에요).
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
    SText { text: qsTr("게임"); font.pixelSize: 18; font.weight: Font.DemiBold }
    Flow {
        width: parent.width; spacing: 12
        Repeater { model: gr.res; GameCard { game: modelData; width: Math.floor((gr.width - (gr.cols - 1) * 12) / gr.cols); onOpen: gstore.open(modelData) } }
    }
    Item { width: 1; height: 4 }
}
