// 하는 일: 게임 목록과 게임 버튼 동작(실행, 설치)을 한곳에서 맡아요. 화면에 보이는 것은 없어요.
// 부르는 곳: store/qml/main.qml (id: gstore). GamesPage, GameCard, GameResults 가 gstore 라는 이름으로 써요.
import QtQuick
import DelayUI
import DelaySys

// Shared state of the Store's game catalog (storegames.py): one instance in main.qml (id: gstore).
// Used by GamesPage, GameCard and GameResults. Loads lazily: nothing happens until a game view asks.
Item {
    id: gs
    visible: false
    property var cat: null               // storegames.view()
    property bool loading: false
    property var after: ({})             // installer key -> { argv, name }: start once the dependency is installed
    property string busyId: ""           // game whose button was just pressed (short lock against double clicks)

    // A reload asked for while one runs is not dropped: that answer may have been read before the install
    // that asked for it ended (the button stayed "설치"). One more runs after the current one.
    property bool again: false
    function reload() {
        if (loading) { again = true; return }
        loading = true
        again = false
        win.call("storegames.view", [], function(r) {
            gs.loading = false
            if (r && r.games && !win.same(r, gs.cat)) gs.cat = r
            if (gs.again) gs.reload()
        })
    }
    function ensure() { if (!cat) reload() }
    function game(id) {
        var l = cat ? cat.games : []
        for (var i = 0; i < l.length; i++) if (l[i].id === id) return l[i]
        return null
    }
    function jobKey(g) { var a = g && g.act ? g.act : {}; return a.kind === "dep" ? a.dep.id : a.kind === "flatpak" ? a.app.id : "" }
    function job(g) { var k = jobKey(g); return k ? store.jobs[k] : undefined }
    function openSettings() { sys.detach(["delay-settings", "appsupport#windows"]) }
    function open(g) {
        win.gameId = g.id
        if (win.view !== "games") win.go("games")       // (the search stays: the back arrow returns to the results)
    }
    function act(g) {
        var a = g.act || {}
        if (a.kind === "run") {
            busyId = g.id; unlock.restart()
            sys.detach(a.argv)
            if (a.toast) toast.show(a.toast, "g:check")
        } else if (a.kind === "dep") {
            var p = Object.assign({}, after); p[a.dep.id] = { argv: a.argv, name: g.nameKo }; after = p
            store.install(a.dep)
            if (a.toast) toast.show(a.toast, "g:check")
        } else if (a.kind === "flatpak") {
            store.install(a.app)
        } else if (a.kind === "manual") {
            open(g)
        }
    }
    // 버튼을 누르고 5초 뒤에 잠금을 풀고 목록을 다시 읽어요 (Steam이 켜지는 동안 두 번 누르지 않게).
    Timer { id: unlock; interval: 5000; onTriggered: { gs.busyId = ""; gs.reload() } }
    Connections {
        target: installer
        function onFinished(key, ok, msg) {
            var p = gs.after[key]
            if (p) {
                var n = Object.assign({}, gs.after); delete n[key]; gs.after = n
                if (ok) sys.detach(p.argv)
            }
            if (gs.cat) gs.reload()
        }
    }
}
