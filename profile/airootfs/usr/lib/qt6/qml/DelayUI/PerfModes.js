.pragma library
// The four performance modes (delay-perfmode): names, glyphs and what each one changes, shown on the
// confirmation card before a switch (Control Center chip, 설정 › 시스템 › 전원). One list for both.
// `lines` are what really changes (see /usr/local/bin/delay-perfmode); the 최소 memory figure is the
// measured idle session of docs/ko/hw-tier.md (PSS of the whole user session, 8 GB VM).
var modes = [
    { id: "normal", name: "일반", glyph: "sparkle", short: "모든 효과",
      lines: ["모든 효과와 애니메이션 켬 (이 PC의 기본)", "유리 효과 · 둥근 창 모서리 켬", "전원 모드와 화면 주사율은 원래대로"] },
    { id: "gaming", name: "게이밍", glyph: "gamepad", short: "최고 성능",
      lines: ["CPU · GPU 최고 성능, 게임용 스케줄러", "업데이트 · 스냅샷 · 색인 작업은 게임 후로 연기", "유리 효과 · 애니메이션 끔, 마우스 가속 끔"] },
    { id: "saver", name: "절전", glyph: "battery", short: "배터리 오래",
      lines: ["배터리 오래: 전원 모드 절전", "화면 60Hz (더 높은 주사율로 쓰는 중이면)", "블러 끔 · 애니메이션 짧게 · 불투명한 패널"] },
    { id: "minimal", name: "최소", glyph: "leaf", short: "가장 가볍게",
      lines: ["대기 메모리 약 %MB% MB: 일반보다 약 70 MB 적게 (다음 로그인부터, 8 GB PC 측정)", "애니메이션 / 블러 / 창 효과 끔, 불투명한 패널", "일부 기능 끔: 앱 미리 시작, 둥근 창 모서리"] }
]
// measured idle memory of a fresh 최소 session (PSS of all user processes, 8 GB VM: 614 / 623 MB against 687 / 688 in 일반;
// on the potato tier 최소 is what the PC already runs: 646 / 648 against 636 / 650, docs/ko/hw-tier.md)
var minimalMb = 620
function find(id) {
    for (var i = 0; i < modes.length; i++) if (modes[i].id === id) return modes[i]
    return modes[0]
}
function index(id) {
    for (var i = 0; i < modes.length; i++) if (modes[i].id === id) return i
    return 0
}
function lines(id) {
    return find(id).lines.map(function (l) { return l.replace("%MB%", String(minimalMb)) })
}
