// 하는 일: 검색 결과를 종류(계산, 단위, 웹, 앱, 설정)로 나누고 보여 줄 글자를 다듬는 함수들이에요.
// 부르는 곳: DelayShell/SearchModel.qml.
.pragma library
.import "../DelayUI/Tr.js" as Tr

// Classifies KRunner (Milou) matches for the Start / Command bar result rows (§4.3, §5).

function kindOf(matchId, category) {
    var id = String(matchId || "").toLowerCase()
    var cat = String(category || "").toLowerCase()
    if (id.indexOf("calculator") === 0 || id.indexOf("qalculate") === 0 || cat === "calculator" || cat === "계산기")
        return "calc"
    if (id.indexOf("unitconverter") === 0 || cat.indexOf("unit") >= 0 || cat.indexOf("단위") >= 0)
        return "unit"
    // KF6 ids: "krunner_webshortcuts_https://…" (the default search engine is added 250 ms after the other
    // runners finished, as a fallback: a late row that only repeated our own 웹에서 검색 row)
    if (id.indexOf("webshortcuts") >= 0 || id.indexOf("websearch") === 0)
        return "web"
    // KF6 application matches have exec:/// ids
    if (id.indexOf("krunner_services") === 0 || id.indexOf("services") === 0 || id.indexOf("exec://") === 0)
        return "app"
    if (id.indexOf("krunner_systemsettings") === 0)
        return "settings"
    return "other"
}

// left part of "5 ft in cm" / "40 usd to eur" -> "5 ft" / "40 usd"
function conversionSource(query) {
    var q = String(query).trim()
    var m = q.split(/\s+(?:in|to|as|into|->|=|>)\s+/i)
    return m.length > 1 ? m[0] : q
}

function isAnswer(kind) {
    return kind === "calc" || kind === "unit"
}

function glyphFor(kind) {
    if (kind === "calc") return "calculator"
    if (kind === "unit") return "arrow-left-right"
    if (kind === "web") return "globe"
    return ""
}

// subtitle shown for an answer row: "2450*0.18 = · Enter 키를 눌러 복사"
function answerSubtitle(kind, query, subtext) {
    var left = kind === "unit" ? conversionSource(query) : String(query).trim().replace(/^=/, "")
    var parts = [left + " ="]
    if (kind === "unit" && subtext && /\d{4}-\d{2}-\d{2}/.test(subtext))
        parts.push(Tr.t("%1 기준 환율").replace("%1", String(subtext).match(/\d{4}-\d{2}-\d{2}/)[0]))
    parts.push(Tr.t("Enter 키를 눌러 복사"))
    return parts.join("  ·  ")
}

// "152.4 centimeters (cm)" -> "152.4 cm", "36.57 euros (EUR)" -> "36.57 EUR", "= 441" -> "441"
function prettyAnswer(display) {
    var d = String(display).replace(/^=\s*/, "").trim()
    var m = d.match(/^([-+]?[\d.,\s]+(?:e[-+]?\d+)?)\s+[^()]*\(([^)]+)\)$/i)
    return m ? (m[1].trim() + " " + m[2].trim()) : d
}

// value to put on the clipboard for an answer ("152.4 cm" -> "152.4 cm", "441" -> "441")
function answerValue(display) {
    return String(display).replace(/^=\s*/, "").trim()
}

function webSearchUrl(query) {
    return "https://duckduckgo.com/?q=" + encodeURIComponent(query)
}

// "gg:foo", "wp:foo": an explicit web shortcut keyword, the only case where a webshortcuts match is wanted
function explicitWebShortcut(query) {
    return /^[a-z0-9]{1,8}:\S/i.test(String(query).trim())
}

// DelayOS's own apps first among equal matches ("calc": 계산기 before KCalc and LibreOffice Calc, as Windows
// puts its own Calculator first); the runners' order is kept otherwise
function isDelayApp(matchId) {
    return String(matchId || "").indexOf("exec:///usr/bin/delay-") === 0
}
