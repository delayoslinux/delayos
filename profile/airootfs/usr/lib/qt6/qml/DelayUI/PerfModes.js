// 하는 일: 전원 모드 세 가지(최고 성능, 균형, 절전)의 이름, 아이콘, 설명 글이에요. 옛 이름도 새 이름으로 바꿔 줘요.
// 부르는 곳: 제어 센터(ControlCenter.qml), 설정 앱(apps/settings/qml/pages/Power.qml).
.pragma library
.import "Tr.js" as Tr
// The three power modes (delay-perfmode, round 17): names, glyphs and what each one changes, shown on the
// confirmation card before a switch (Control Center, 설정 › 시스템 › 전원 및 배터리). One list for both.
// `lines` are what really changes (see /usr/local/bin/delay-perfmode). 게임 모드 is not a power mode: it is its
// own switch (Control Center, Win+G, delay-gamemode).
// Older mode names (normal, gaming, minimal) are read as their new mode: canon().
var modes = [
    { id: "performance", name: Tr.t("최고 성능"), glyph: "activity", short: Tr.t("최고 성능"),
      lines: [Tr.t("전원 프로필: 성능 (CPU가 더 빨리, 더 높은 클럭으로)"), Tr.t("효과와 애니메이션은 이 PC의 기본 그대로"), Tr.t("배터리를 더 빨리 씁니다")] },
    { id: "balanced", name: Tr.t("균형"), glyph: "sparkle", short: Tr.t("권장"),
      lines: [Tr.t("성능과 전력 소비의 균형 (이 PC의 기본)"), Tr.t("모든 효과와 애니메이션 켬"), Tr.t("전원 프로필과 화면 주사율은 원래대로")] },
    { id: "saver", name: Tr.t("절전"), glyph: "battery", short: Tr.t("배터리 오래"),
      lines: [Tr.t("전원 프로필: 절전, 화면 60Hz (더 높은 주사율로 쓰는 중이면)"), Tr.t("블러 · 창 효과 · 애니메이션 끔, 불투명한 패널"), Tr.t("앱 미리 시작 끔: 대기 메모리 약 70 MB 적게")] }
]
function canon(id) {
    if (id === "normal" || id === "gaming") return "balanced"
    if (id === "minimal") return "saver"
    return (id === "performance" || id === "saver") ? id : "balanced"
}
function find(id) {
    id = canon(id)
    for (var i = 0; i < modes.length; i++) if (modes[i].id === id) return modes[i]
    return modes[1]
}
function index(id) {
    id = canon(id)
    for (var i = 0; i < modes.length; i++) if (modes[i].id === id) return i
    return 1
}
function lines(id) {
    return find(id).lines
}
