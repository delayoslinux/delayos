// 하는 일: 영문 자판 글쇠(예: dkssud)를 두벌식 규칙으로 한글(안녕)로 바꿔 주는 함수들이에요.
// 부르는 곳: plasmoids/org.delayos.commandbar/contents/ui/CommandBar.qml.
.pragma library
// Hangul by the rules of the two-set (두벌식) keyboard, for the command bar.
//
// Keys typed on the empty desktop reach the bar as Latin letters even while the Hangul input method is on
// (the desktop is no text field, so the input method never sees them). For the word that was started
// there the bar composes the Hangul itself (CommandBar.qml): fromKeys() turns the keys into jamo and
// compose() builds the syllables the keyboard would have built.
var CHO = "ㄱㄲㄴㄷㄸㄹㅁㅂㅃㅅㅆㅇㅈㅉㅊㅋㅌㅍㅎ"
var JUNG = "ㅏㅐㅑㅒㅓㅔㅕㅖㅗㅘㅙㅚㅛㅜㅝㅞㅟㅠㅡㅢㅣ"
var JONG = ["", "ㄱ", "ㄲ", "ㄳ", "ㄴ", "ㄵ", "ㄶ", "ㄷ", "ㄹ", "ㄺ", "ㄻ", "ㄼ", "ㄽ", "ㄾ", "ㄿ", "ㅀ", "ㅁ", "ㅂ", "ㅄ",
            "ㅅ", "ㅆ", "ㅇ", "ㅈ", "ㅊ", "ㅋ", "ㅌ", "ㅍ", "ㅎ"]
var KEYS = { r: "ㄱ", R: "ㄲ", s: "ㄴ", e: "ㄷ", E: "ㄸ", f: "ㄹ", a: "ㅁ", q: "ㅂ", Q: "ㅃ", t: "ㅅ", T: "ㅆ", d: "ㅇ",
             w: "ㅈ", W: "ㅉ", c: "ㅊ", z: "ㅋ", x: "ㅌ", v: "ㅍ", g: "ㅎ",
             k: "ㅏ", o: "ㅐ", i: "ㅑ", O: "ㅒ", j: "ㅓ", p: "ㅔ", u: "ㅕ", P: "ㅖ", h: "ㅗ", y: "ㅛ", n: "ㅜ", b: "ㅠ",
             m: "ㅡ", l: "ㅣ" }
var VPAIR = { "ㅗㅏ": "ㅘ", "ㅗㅐ": "ㅙ", "ㅗㅣ": "ㅚ", "ㅜㅓ": "ㅝ", "ㅜㅔ": "ㅞ", "ㅜㅣ": "ㅟ", "ㅡㅣ": "ㅢ" }
var CPAIR = { "ㄱㅅ": "ㄳ", "ㄴㅈ": "ㄵ", "ㄴㅎ": "ㄶ", "ㄹㄱ": "ㄺ", "ㄹㅁ": "ㄻ", "ㄹㅂ": "ㄼ", "ㄹㅅ": "ㄽ", "ㄹㅌ": "ㄾ",
              "ㄹㅍ": "ㄿ", "ㄹㅎ": "ㅀ", "ㅂㅅ": "ㅄ" }
var SPLIT = {}
for (var k1 in VPAIR) SPLIT[VPAIR[k1]] = k1
for (var k2 in CPAIR) SPLIT[CPAIR[k2]] = k2

function isVowel(c) { return c >= "ㅏ" && c <= "ㅣ" }
function isConsonant(c) { return c >= "ㄱ" && c <= "ㅎ" }

// Latin keys -> jamo (other characters stay)
function fromKeys(s) {
    var out = ""
    for (var i = 0; i < s.length; ++i) {
        var c = s[i]
        out += KEYS[c] || KEYS[c.toLowerCase()] || c
    }
    return out
}

// single jamo -> syllables, as the keyboard builds them
function compose(s) {
    var out = "", cho = "", jung = "", jong = ""
    function flush() {
        if (cho && jung)
            out += String.fromCharCode(0xAC00 + (CHO.indexOf(cho) * 21 + JUNG.indexOf(jung)) * 28 + JONG.indexOf(jong))
        else
            out += cho + jung
        cho = ""; jung = ""; jong = ""
    }
    for (var i = 0; i < s.length; ++i) {
        var c = s[i]
        if (isConsonant(c) && CHO.indexOf(c) >= 0) {
            if (cho && jung) {
                if (!jong && JONG.indexOf(c) > 0) { jong = c; continue }
                if (jong && CPAIR[jong + c]) { jong = CPAIR[jong + c]; continue }
            }
            flush()
            cho = c
        } else if (isVowel(c)) {
            if (cho && jung && jong) {
                // the last consonant starts the next syllable
                var parts = SPLIT[jong] || jong
                var next = parts[parts.length - 1]
                jong = parts.length > 1 ? parts[0] : ""
                flush()
                cho = next; jung = c
            } else if (jung && VPAIR[jung + c]) {
                jung = VPAIR[jung + c]
            } else if (cho && !jung) {
                jung = c
            } else {
                flush()
                jung = c
            }
        } else {
            flush()
            out += c
        }
    }
    flush()
    return out
}
