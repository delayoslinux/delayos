// 하는 일: 모양 설정(다크/라이트, 강조색, 독 모양, 배경 그림)의 지금 상태를 한곳에 모아 둔 것이에요.
// 부르는 곳: 설정 페이지 Background, Colours, Personalisation, System (qml/pages/).
import QtQuick
import DelayUI

// Shared appearance state for Personalisation pages (loaded once per page).
QtObject {
    id: ap
    property var st: ({ mode: "dark", accent: Theme.accent.toString(), accentName: "블루", layout: "taskbar", autohide: false, wallpaper: "" })
    property var walls: []
    readonly property var cur: {
        for (var i = 0; i < walls.length; i++) if (walls[i].id === st.wallpaper || walls[i].day === st.wallpaper || walls[i].night === st.wallpaper) return walls[i]
        // "내 사진 사용": a picture of the person's own is in no list. It was shown as the first DelayOS wallpaper
        // (preview, selection border, the name under 개인 설정 › 배경).
        var w = String(st.wallpaper || "")
        for (i = 0; i < walls.length; i++) if (String(walls[i].id).charAt(0) === "/" && w.indexOf(walls[i].id + "/") === 0) return walls[i]      // a file inside a wallpaper package
        // only an image file can be shown as "own"; a wallpaper package folder (before the list has loaded) cannot
        if (w.charAt(0) === "/" && /\.(png|jpe?g|webp|svg|bmp|gif|avif|jxl)$/i.test(w)) return { id: w, name: w.substring(w.lastIndexOf("/") + 1), day: w, night: w, own: true }
        return walls.length ? walls[0] : null
    }
    readonly property string modeLabel: ({ light: qsTr("라이트"), dark: qsTr("다크"), auto: qsTr("자동(일몰)") })[st.mode] || qsTr("다크")
    // accent names are stored as written in Theme.accents (Korean); shown in the UI language
    function accentLabel(n) {
        return ({ "블루": qsTr("블루"), "스카이": qsTr("스카이"), "틸": qsTr("틸"), "그린": qsTr("그린"), "앰버": qsTr("앰버"), "오렌지": qsTr("오렌지"),
                  "레드": qsTr("레드"), "핑크": qsTr("핑크"), "바이올렛": qsTr("바이올렛"), "인디고": qsTr("인디고"), "그레이": qsTr("그레이") })[n] || n
    }
    function thumb(w, dark) { return w ? (dark ? w.night : w.day) : "" }
    // both backend calls at once (they were one after the other: the page waited for the sum); the answers are
    // applied together, so `cur` never shows the first wallpaper of the list before the state has arrived
    // 주의(성능): 이걸 바꾸면 느려져요 — 두 요청을 한꺼번에 보내요. 차례로 보내면 기다리는 시간이 둘을 더한 만큼 돼요.
    function load() {
        var got = { n: 0, st: null, walls: null }
        function done() {
            if (++got.n < 2) return
            if (got.st) ap.st = got.st
            if (got.walls) ap.walls = got.walls
        }
        win.call("sb.appearance.state", [], function(r) { if (r && !r.error) got.st = r; done() })
        win.call("sb.appearance.wallpapers", [], function(w) { if (Array.isArray(w)) got.walls = w; done() })
    }
}
