// 하는 일: 없어진 "게이밍" 위젯(org.delayos.gamingtoggle)을 옛 사용자의 패널에서 떼어 내요.
// 부르는 곳: Plasma 가 사용자마다 다음 로그인 때 한 번만 실행해요 (updates 폴더의 스크립트).
// DelayOS round 17: the taskbar "게이밍" pill (org.delayos.gamingtoggle) is gone; 게임 모드 is a switch in the
// Control Center and 설정 › 전원 및 배터리 (Win+G stays). Plasma runs this once per user at the next login and
// takes the widget off every panel that still has it (the plasmoid itself is no longer installed).
panels().forEach(function (p) {
    p.widgets("org.delayos.gamingtoggle").forEach(function (w) { w.remove(); });
});
