// 하는 일: 화면 글자 번역이에요. Tr.t("한국어") 를 부르면 세션 언어에 맞는 글자를 돌려줘요 (한국어면 그대로).
// 부르는 곳: `import DelayUI` 한 셸 QML 전부, 잠금 화면(LockScreen.qml), 로그인 화면(sddm Main.qml),
//           DelayUI/PerfModes.js, DelayShell/ResultLogic.js, org/delayos/shell/apps.js.
.pragma library
.import "TrTable.js" as Table
// UI texts for QML that runs outside the DelayOS apps (docs/en/i18n.md): the DelayUI controls, the shell
// (plasmoids, DelayShell, org.delayos.shell), the lock screen, the login screen and the installer pages.
// Those hosts (plasmashell, kscreenlocker, sddm-greeter, Calamares) load no DelayOS .qm table, so qsTr()
// cannot translate there. The source texts stay Korean:
//
//     import DelayUI                 // (inside DelayUI: import "Tr.js" as Tr)
//     text: Tr.t("다시 시작")        // Korean session: as written; other languages: their table, else English
//
// TrTable.js is generated from /usr/share/delayos/i18n/<lang>.json by tools/i18n-jstable.sh: one table per
// language (T["en"], T["de"], T["pt-BR"], ...) with only the texts these files use (Tr.t("...")).
// The language is the UI language of the process (LANGUAGE first, then LC_ALL / LC_MESSAGES / LANG), read once.
// Lookup chain: pt-BR -> pt_BR -> pt -> en; a text with no entry anywhere stays Korean.

var lang = (function () {
    var l = Qt.locale()
    var u = l.uiLanguages
    return String(((u && u.length) ? u[0] : l.name) || "en")
})()
var ko = lang.toLowerCase().indexOf("ko") === 0

var chain = (function () {
    if (ko)
        return []
    var c = [], ll = lang.split(/[-_]/)[0].toLowerCase()
    if (/[-_]/.test(lang))
        c.push(lang.replace("_", "-"), lang.replace("-", "_"))
    c.push(ll)
    if (ll !== "en")
        c.push("en")
    var out = []
    for (var i = 0; i < c.length; i++)
        if (Table.T[c[i]])
            out.push(Table.T[c[i]])
    return out
})()

function t(s) {
    if (ko || !s)
        return s
    for (var i = 0; i < chain.length; i++) {
        var v = chain[i][s]
        if (v !== undefined)
            return v
    }
    return s
}
