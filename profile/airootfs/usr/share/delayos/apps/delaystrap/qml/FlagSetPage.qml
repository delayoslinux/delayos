// 하는 일: FastFlag 설정 페이지예요 — Roblox 가 허용한 플래그를 스위치·슬라이더로 바꿔요.
// 부르는 곳: main.qml 의 페이지 Loader(files.flagset). 저장은 dsback.set_fflags 가 해요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// FastFlag 설정: friendly controls for the flags Roblox still honours (its September 2025 allowlist, the
// same set Sober documents). Every control writes into config.json's "fflags"; "자동" removes the flag.
Page {
    id: pg
    icon: "g:sun"
    title: qsTr("FastFlag 설정")
    subtitle: qsTr("Roblox가 허용한 Fast Flag만 보여 줍니다. 다음에 Roblox를 시작할 때 적용됩니다.")
    // app.st.fflags(목록)를 "이름 → 값" 표로 바꿔 둔 거예요. 아래 스위치·슬라이더가 모두 이 표를 봐요. 값에 null 을 보내면 플래그를 지워요(= 자동)
    readonly property var f: { var m = {}; (app.st.fflags || []).forEach(function(x) { m[x.name] = x.value }); return m }
    function has(n) { return pg.f[n] !== undefined }
    // r.kept: flags the user typed into config.json by hand are not removed by "자동" (dsback's flags-manifest.json);
    // the FastFlag 편집기 can delete them after asking
    function setMany(m, okMsg) { app.call("dsback.set_fflags", [m], function(r) {
        if (r && r.ok) {
            app.load()
            if (r.kept && r.kept.length) toast.show(qsTr("config.json에 직접 넣은 플래그는 그대로 두었습니다: ") + r.kept.join(", "), "g:check")
            else if (okMsg) toast.show(okMsg, "g:check")
        } else toast.show(qsTr("저장하지 못했습니다"), "g:cross") }) }
    function set(n, v) { var m = {}; m[n] = v; setMany(m) }
    function profile(p) {
        var all = { perf: { FIntDebugForceMSAASamples: 1, DFIntCSGLevelOfDetailSwitchingDistance: 0, FIntFRMMaxGrassDistance: 0, FIntFRMMinGrassDistance: 0, DFFlagDebugPauseVoxelizer: true },
                    balanced: { FIntDebugForceMSAASamples: 1, DFIntCSGLevelOfDetailSwitchingDistance: null, FIntFRMMaxGrassDistance: null, FIntFRMMinGrassDistance: null, DFFlagDebugPauseVoxelizer: null },
                    quality: { FIntDebugForceMSAASamples: 4, DFIntCSGLevelOfDetailSwitchingDistance: null, FIntFRMMaxGrassDistance: null, FIntFRMMinGrassDistance: null, DFFlagDebugPauseVoxelizer: null } }[p]
        pg.setMany(all, qsTr("프로필을 적용했습니다"))   // 12-10: the toast after the write, not before it
    }

    SHeader { text: qsTr("프로필") }
    RowLayout { spacing: 8
        SButton { text: qsTr("성능 (최저 지연)"); onClicked: pg.profile("perf") }
        SButton { kind: "accent"; text: qsTr("균형 (권장)"); onClicked: pg.profile("balanced") }
        SButton { text: qsTr("화질"); onClicked: pg.profile("quality") }
        SButton { kind: "link"; text: qsTr("공식 허용 목록"); onClicked: sys.openUrl("https://devforum.roblox.com/t/allowlist-for-local-client-configuration-via-fast-flags/3966569") } }

    SHeader { text: qsTr("렌더링 및 그래픽") }
    SRow { icon: "g:sun"; title: qsTr("안티앨리어싱 (MSAA)"); subtitle: qsTr("1x = 끔. 끄면 GPU 부담과 지연이 줄어듭니다")
        SDropdown { model: [qsTr("자동"), qsTr("1x (끔)"), "2x", "4x"]; currentIndex: pg.has("FIntDebugForceMSAASamples") ? [0, 1, 2, 0, 3][pg.f.FIntDebugForceMSAASamples] || 0 : 0
                    onActivated: function(i) { pg.set("FIntDebugForceMSAASamples", [null, 1, 2, 4][i]) } } }
    SRow { icon: "g:monitor"; title: qsTr("텍스처 품질"); subtitle: qsTr("자동 = Roblox가 정함")
        SDropdown { model: [qsTr("자동"), qsTr("가장 낮음"), qsTr("낮음"), qsTr("보통"), qsTr("높음")]
                    currentIndex: pg.f.DFFlagTextureQualityOverrideEnabled === true && pg.has("DFIntTextureQualityOverride") ? Number(pg.f.DFIntTextureQualityOverride) + 1 : 0
                    onActivated: function(i) { pg.setMany({ DFFlagTextureQualityOverrideEnabled: i === 0 ? null : true, DFIntTextureQualityOverride: i === 0 ? null : i - 1 }) } } }
    SRow { icon: "g:monitor"; title: qsTr("그래픽 품질 단계 고정"); subtitle: qsTr("0~21. 자동이 아니면 게임 안의 그래픽 슬라이더와 시야 거리를 대신합니다")
        RowLayout { spacing: 8
            SSlider { implicitWidth: 160; from: 0; to: 21; stepSize: 1; value: pg.has("DFIntDebugFRMQualityLevelOverride") ? Number(pg.f.DFIntDebugFRMQualityLevelOverride) : 0
                      onCommitted: function(v) { pg.set("DFIntDebugFRMQualityLevelOverride", Math.round(v)) } }
            SText { text: pg.has("DFIntDebugFRMQualityLevelOverride") ? String(pg.f.DFIntDebugFRMQualityLevelOverride) : qsTr("자동"); role: "sub"; Layout.preferredWidth: 30 }
            SButton { text: qsTr("자동"); enabled: pg.has("DFIntDebugFRMQualityLevelOverride"); onClicked: pg.set("DFIntDebugFRMQualityLevelOverride", null) } } }
    SRow { icon: "g:moon"; title: qsTr("회색 하늘"); subtitle: qsTr("하늘을 단색 회색으로(별 없음)")
        SToggle { checked: pg.f.FFlagDebugSkyGray === true; onToggled: function(on) { pg.set("FFlagDebugSkyGray", on ? true : null) } } }
    SRow { icon: "g:sun"; title: qsTr("복셀 조명 끄기"); subtitle: qsTr("조명 계산을 줄여 프레임이 오릅니다(그림자가 단순해짐)")
        SToggle { checked: pg.f.DFFlagDebugPauseVoxelizer === true; onToggled: function(on) { pg.set("DFFlagDebugPauseVoxelizer", on ? true : null) } } }

    SHeader { text: qsTr("엔진") }
    SRow { icon: "g:sun"; title: qsTr("풀 거리"); subtitle: qsTr("0 = 풀 없음(가장 가벼움). 자동이면 Roblox 기본")
        RowLayout { spacing: 8
            SSlider { implicitWidth: 160; from: 0; to: 1000; stepSize: 10; value: pg.has("FIntFRMMaxGrassDistance") ? Number(pg.f.FIntFRMMaxGrassDistance) : 1000
                      onCommitted: function(v) { pg.setMany({ FIntFRMMaxGrassDistance: Math.round(v), FIntFRMMinGrassDistance: 0 }) } }
            SText { text: pg.has("FIntFRMMaxGrassDistance") ? String(pg.f.FIntFRMMaxGrassDistance) : qsTr("자동"); role: "sub"; Layout.preferredWidth: 34 }
            SButton { text: qsTr("자동"); enabled: pg.has("FIntFRMMaxGrassDistance"); onClicked: pg.setMany({ FIntFRMMaxGrassDistance: null, FIntFRMMinGrassDistance: null }) } } }
    SRow { icon: "g:sun"; title: qsTr("풀 흔들림 줄이기"); subtitle: qsTr("동작 줄이기 계수")
        SToggle { checked: pg.has("FIntGrassMovementReducedMotionFactor"); onToggled: function(on) { pg.set("FIntGrassMovementReducedMotionFactor", on ? 0 : null) } } }
    SRow { icon: "g:package"; title: qsTr("메시 세부 정보 (CSG LOD 거리)"); subtitle: qsTr("0~1000 스터드. 낮을수록 먼 곳의 모델을 단순하게 그립니다")
        RowLayout { spacing: 8
            SSlider { implicitWidth: 160; from: 0; to: 1000; stepSize: 10; value: pg.has("DFIntCSGLevelOfDetailSwitchingDistance") ? Number(pg.f.DFIntCSGLevelOfDetailSwitchingDistance) : 1000
                      onCommitted: function(v) { pg.set("DFIntCSGLevelOfDetailSwitchingDistance", Math.round(v)) } }
            SText { text: pg.has("DFIntCSGLevelOfDetailSwitchingDistance") ? String(pg.f.DFIntCSGLevelOfDetailSwitchingDistance) : qsTr("자동"); role: "sub"; Layout.preferredWidth: 34 }
            SButton { text: qsTr("자동"); enabled: pg.has("DFIntCSGLevelOfDetailSwitchingDistance"); onClicked: pg.set("DFIntCSGLevelOfDetailSwitchingDistance", null) } } }

    SText { role: "sub"; Layout.fillWidth: true; Layout.topMargin: 10; wrapMode: Text.Wrap
        text: qsTr("FPS 해제, 모션 블러, 프레임 생성, 원격 분석 차단 같은 플래그는 허용 목록에 없어 Roblox가 무시합니다. 렌더러(Vulkan/OpenGL)는 설정 › 렌더링에서 고릅니다.") }
}
