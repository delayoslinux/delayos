// DelayOS round 17: the taskbar "게이밍" pill (org.delayos.gamingtoggle) is gone; 게임 모드 is a switch in the
// Control Center and 설정 › 전원 및 배터리 (Win+G stays). Plasma runs this once per user at the next login and
// takes the widget off every panel that still has it (the plasmoid itself is no longer installed).
panels().forEach(function (p) {
    p.widgets("org.delayos.gamingtoggle").forEach(function (w) { w.remove(); });
});
