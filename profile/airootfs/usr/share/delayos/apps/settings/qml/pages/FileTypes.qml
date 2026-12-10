// 하는 일: 파일 형식별 기본 앱 페이지예요. 사진, 동영상, 음악, 문서 같은 형식마다 여는 앱을 고르고, 확장자로 형식을 찾아요.
// (12-11: KDE의 파일 연결 창 대신. ~/.config/mimeapps.list에 KDE와 같은 방식으로 저장해요)
// 부르는 곳: 기본 앱 페이지의 "파일 형식별 기본 앱" (registry.js의 filetypes).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

SPage {
    id: pg
    property var common: []
    property var all: []
    property var apps: ({})          // desktop id -> { n: name, i: icon }
    property var defs: ({})          // mime -> default desktop id (changes here without rebuilding the rows)
    property bool loaded: false
    property string q: ""
    property var extHit: null        // the type found for ".xyz" when it is not in the lists
    readonly property int maxShown: 40
    function refresh() {
        win.call("sb.filetypes.list_types", [], function(r) {
            if (!r || r.error) return
            var d = {}
            r.common.concat(r.all).forEach(function(x) { d[x.m] = x.def })
            pg.apps = r.apps; pg.defs = d; pg.common = r.common; pg.all = r.all; pg.loaded = true
        })
    }
    readonly property var groups: ({ photo: qsTr("사진"), video: qsTr("동영상"), music: qsTr("음악"), doc: qsTr("문서"), archive: qsTr("압축 파일"), web: qsTr("웹") })
    function extText(x) { return x.e.length ? x.e.map(function(e) { return "." + e }).join(", ") : x.m }
    function match(x, f) {
        return x.d.toLowerCase().indexOf(f) >= 0 || x.m.indexOf(f) >= 0
            || x.e.some(function(e) { return ("." + e).indexOf(f) >= 0 })
    }
    // search: the common and the other types that match (at most maxShown rows are built)
    readonly property var found: {
        var f = q.trim().toLowerCase()
        if (!f) return []
        var r = []
        var lists = [common, all]
        for (var l = 0; l < 2 && r.length < maxShown; l++)
            for (var i = 0; i < lists[l].length && r.length < maxShown; i++)
                if (match(lists[l][i], f)) r.push(lists[l][i])
        return r
    }
    readonly property int foundAll: {
        var f = q.trim().toLowerCase(), n = 0
        if (!f) return 0
        for (var i = 0; i < common.length; i++) if (match(common[i], f)) n++
        for (var j = 0; j < all.length; j++) if (match(all[j], f)) n++
        return n
    }
    // ".xyz" that no listed type has: ask the mime database which type it is
    onQChanged: {
        pg.extHit = null
        var f = q.trim()
        if (/^\.[A-Za-z0-9_+-]{1,32}$/.test(f)) {
            win.call("sb.filetypes.by_ext", [f], function(r) {
                if (pg.q.trim() !== f || !r || !r.m) return
                if (pg.found.some(function(x) { return x.m === r.m })) return
                var a = Object.assign({}, pg.apps); for (var k in r.names) a[k] = r.names[k]; pg.apps = a
                var d = Object.assign({}, pg.defs); d[r.m] = r.def; pg.defs = d
                pg.extHit = r
            })
        }
    }
    function setDefault(dd, mime, id) {
        win.call("sb.filetypes.set_default", [mime, id], function(r) {
            if (r && r.def !== undefined) { var d = Object.assign({}, pg.defs); d[mime] = r.def; pg.defs = d }
            dd.sync()
            if (!r || r.ok !== true) win.toast(qsTr("기본 앱을 바꾸지 못했습니다"), "g:cross")
        })
    }
    // typing waits a moment before searching (one pass over the list per pause, not per key)
    Timer { id: qTimer; interval: 150; onTriggered: pg.q = field.query }

    // the rows: the common types, or the search results (a ".xyz" the lists do not have first)
    readonly property var shown: !q.trim() ? common : (extHit ? [extHit] : []).concat(found)

    SField {
        id: field
        Layout.bottomMargin: 8
        implicitWidth: 320
        placeholder: qsTr("파일 형식 또는 확장자 검색 (예: .mkv)")
        onQueryChanged: qTimer.restart()
    }
    SText { visible: !pg.loaded; text: qsTr("파일 형식을 불러오는 중…"); role: "sub"; Layout.bottomMargin: 4 }
    SHeader { visible: pg.loaded && !pg.q.trim(); text: qsTr("자주 쓰는 형식") }

    // one row per type: description, extensions, the app that opens it now and the apps that can
    Repeater {
        model: pg.shown
        SRow {
            id: row
            required property var modelData
            readonly property var ft: modelData
            readonly property string cur: pg.defs[ft.m] || ""
            appIcon: ft.ic || "unknown"
            title: (ft.g && !pg.q.trim() ? (pg.groups[ft.g] || "") + " · " : "") + ft.d
            subtitle: pg.extText(ft) + (ft.a.length ? "" : qsTr("  ·  이 형식을 여는 앱이 없습니다"))
            SDropdown {
                id: dd
                implicitWidth: 220
                enabled: row.ft.a.length > 0
                model: row.ft.a.map(function(id) { return pg.apps[id] ? pg.apps[id].n : id.replace(/\.desktop$/, "") })
                currentIndex: row.ft.a.indexOf(row.cur)
                displayText: index >= 0 && index < model.length ? model[index] : qsTr("선택 안 됨")
                onActivated: (i) => pg.setDefault(dd, row.ft.m, row.ft.a[i])
            }
        }
    }
    SText {
        visible: pg.loaded && !pg.q.trim(); Layout.topMargin: 6; role: "sub"; Layout.fillWidth: true; wrapMode: Text.Wrap
        text: qsTr("다른 형식은 위 칸에서 이름이나 확장자로 찾으세요 (모두 %1개).").arg(pg.common.length + pg.all.length)
    }
    SText {
        visible: !!pg.q.trim() && !pg.shown.length
        text: qsTr("찾는 형식이 없습니다."); role: "sub"
    }
    SText {
        visible: pg.foundAll > pg.found.length
        text: qsTr("%1개 중 %2개만 표시합니다. 더 자세히 입력하세요.").arg(pg.foundAll).arg(pg.found.length); role: "sub"
    }
}
