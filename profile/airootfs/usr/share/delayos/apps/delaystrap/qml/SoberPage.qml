import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import QtQuick.Dialogs

// 그래픽 및 성능: presets and every key of Sober's config.json (vinegarhq.org/Sober/Configuration).
// Every change is written at once through dsback (backup first, unknown keys kept).
Page {
    id: pg
    icon: "g:monitor"
    title: "설정"
    subtitle: "Sober 설정 파일(config.json)을 바꿉니다. 바꾸기 전 파일은 자동으로 백업됩니다."
    readonly property var c: app.st.cfg || {}
    readonly property string preset: (app.st.opts || {}).preset || "latency"

    function setKey(k, v) {
        app.call("dsback.set_key", [k, v], function(r) {
            if (r && r.ok) app.load(); else toast.show((r && r.error) || "저장하지 못했습니다", "g:cross")
        })
    }
    function applyPreset(p) {
        app.call("dsback.apply_preset", [p, false], function(r) {
            if (r && r.ok) { app.load(); toast.show("프리셋을 적용했습니다", "g:check") } else toast.show((r && r.error) || "적용하지 못했습니다", "g:cross")
        })
    }

    Rectangle {     // a config file that is not valid JSON is never written to
        id: errBox
        visible: (app.st.cfgError || "") !== ""
        // the warning fades up when a load brings it (swapMs) instead of pushing the page down in one frame
        SAppear { id: errIn; target: errBox }
        onVisibleChanged: if (visible) errIn.play()
        Layout.fillWidth: true; Layout.preferredHeight: errT.implicitHeight + 24; radius: Theme.rSm
        color: Qt.rgba(1, 0.42, 0.42, 0.12); border.width: 1; border.color: Qt.rgba(1, 0.42, 0.42, 0.4)
        SText { id: errT; x: 14; y: 12; width: parent.width - 28; wrapMode: Text.Wrap; text: app.st.cfgError || "" }
    }

    SHeader { text: "프리셋" }
    RowLayout {
        Layout.fillWidth: true; spacing: 8
        Repeater {
            model: [
                { id: "latency", t: "저지연 (권장)", d: "Vulkan, 성능 우선 그래픽, 안티앨리어싱·풀 끔, 수직 동기화 끔, GameMode" },
                { id: "balanced", t: "균형", d: "Vulkan, Sober 기본 그래픽, 수직 동기화 끔" },
                { id: "quality", t: "고화질", d: "Vulkan, 품질 우선 그래픽, MSAA 4x, 수직 동기화 켬" },
                { id: "potato", t: "저사양", d: "약한 PC용: 최저 그래픽 단계, 작은 텍스처, 풀·복셀 조명 끔, 메모리 제한" }
            ]
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: 92; radius: Theme.rMd
                color: pma.containsMouse ? Theme.cardHover : Theme.card
                border.width: pg.preset === modelData.id ? 1.5 : (Theme.dark ? 0 : 1)
                border.color: pg.preset === modelData.id ? Theme.accent : "#E6E7EB"
                ColumnLayout {
                    x: 14; y: 12; width: parent.width - 28; spacing: 4
                    RowLayout { spacing: 6
                        SText { text: modelData.t; font.weight: Font.DemiBold }
                        SIcon { visible: pg.preset === modelData.id; name: "g:check"; size: 14; tint: Theme.accent } }
                    SText { role: "sub"; text: modelData.d; Layout.fillWidth: true; wrapMode: Text.Wrap; maximumLineCount: 3 }
                }
                MouseArea { id: pma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pg.applyPreset(modelData.id) }
            }
        }
    }

    SHeader { text: "렌더링" }
    SRow { icon: "g:monitor"; title: "렌더러"; subtitle: "Vulkan이 지연이 가장 적습니다. 화면이 깨지거나 시작하지 않으면 OpenGL(레거시 렌더링)을 쓰세요."
        SDropdown { model: ["Vulkan", "OpenGL (레거시)"]; currentIndex: pg.c.use_opengl ? 1 : 0; onActivated: function(i) { pg.setKey("use_opengl", i === 1) } } }
    SRow { icon: "g:sun"; title: "그래픽 최적화"; subtitle: "성능 = 프레임 우선, 품질 = 화질 우선"
        SDropdown { model: ["성능", "균형", "품질"]; currentIndex: ["performance", "balanced", "quality"].indexOf(pg.c.graphics_optimization_mode || "balanced")
                    onActivated: function(i) { pg.setKey("graphics_optimization_mode", ["performance", "balanced", "quality"][i]) } } }
    SRow { icon: "g:gamepad"; title: "GameMode"; subtitle: "게임 중 DelayOS 게이밍 모드: 성능 전원, 게임용 스케줄러, X3D V-Cache 코어 우선"
        SToggle { checked: !!pg.c.enable_gamemode; onToggled: function(on) { pg.setKey("enable_gamemode", on) } } }
    SRow { icon: "g:monitor"; title: "HiDPI"; subtitle: "고해상도 화면에서 선명하게(Wayland 전용)"
        SToggle { checked: !!pg.c.enable_hidpi; onToggled: function(on) { pg.setKey("enable_hidpi", on) } } }
    SRow { icon: "g:sun"; title: "FPS 제한 / 해제"; subtitle: "Sober에는 FPS 설정이 없고, Roblox가 FPS 해제 Fast Flag를 허용하지 않습니다. 게임 안 설정의 '최대 프레임 속도'를 쓰세요. 수직 동기화는 실행 옵션에서 끕니다."
        SButton { text: "실행 옵션"; onClicked: app.go("deploy") } }

    SHeader { text: "게임" }
    SRow { icon: "g:web"; title: "서버 위치 표시"; subtitle: "게임에 들어갈 때 접속한 서버의 위치를 보여 줍니다"
        SToggle { checked: !!pg.c.server_location_indicator_enabled; onToggled: function(on) { pg.setKey("server_location_indicator_enabled", on) } } }
    SRow { icon: "g:power"; title: "게임을 나가면 닫기"; subtitle: "게임에서 나가면 Sober를 종료합니다"
        SToggle { checked: !!pg.c.close_on_leave; onToggled: function(on) { pg.setKey("close_on_leave", on) } } }
    SRow { icon: "g:gamepad"; title: "게임패드 권한"; subtitle: "게임에 게임패드 사용을 허용합니다"
        SToggle { checked: !!pg.c.allow_gamepad_permission; onToggled: function(on) { pg.setKey("allow_gamepad_permission", on) } } }
    SRow { icon: "g:monitor"; title: "콘솔 화면"; subtitle: "게임패드에 맞춘 콘솔용 Roblox 화면을 씁니다"
        SToggle { checked: !!pg.c.use_console_experience; onToggled: function(on) { pg.setKey("use_console_experience", on) } } }
    SRow { icon: "g:apk"; title: "모바일 홈 화면"; subtitle: "Roblox 앱의 모바일 홈 화면을 씁니다"
        SToggle { checked: !!pg.c.enable_mobile_home_screen; onToggled: function(on) { pg.setKey("enable_mobile_home_screen", on) } } }
    SRow { icon: "g:cursor"; title: "터치 모드"; subtitle: "터치스크린용 조작"
        SDropdown { model: ["끔", "켬", "숨김(fake-off)"]; currentIndex: ["off", "on", "fake-off"].indexOf(pg.c.touch_mode || "off")
                    onActivated: function(i) { pg.setKey("touch_mode", ["off", "on", "fake-off"][i]) } } }

    SHeader { text: "Discord 및 계정" }
    SRow { icon: "g:web"; title: "Discord 상태 표시"; subtitle: "Discord에 지금 하는 게임을 보여 줍니다"
        SToggle { checked: !!pg.c.discord_rpc_enabled; onToggled: function(on) { pg.setKey("discord_rpc_enabled", on) } } }
    SRow { icon: "g:web"; title: "Discord 참가 버튼"; subtitle: "친구가 Discord에서 바로 참가할 수 있게 합니다"; enabled: !!pg.c.discord_rpc_enabled
        SToggle { checked: !!pg.c.discord_rpc_show_join_button; onToggled: function(on) { pg.setKey("discord_rpc_show_join_button", on) } } }
    SRow { icon: "g:shield"; title: "로그인 정보를 KDE 지갑에 저장 (실험적)"; subtitle: "libsecret으로 Roblox 로그인 정보를 보관합니다"
        SToggle { checked: !!pg.c.use_libsecret; onToggled: function(on) { pg.setKey("use_libsecret", on) } } }

    SHeader { text: "설정 파일" }
    SRow { icon: "g:swap"; title: "백업에서 되돌리기"; subtitle: "마지막으로 바꾸기 전의 config.json으로 돌아갑니다"; enabled: !!app.st.hasBackup
        SButton { text: "되돌리기"; onClicked: app.call("dsback.restore_backup", [], function(r) { toast.show(r && r.ok ? "되돌렸습니다" : ((r && r.error) || "완료하지 못했습니다"), r && r.ok ? "g:check" : "g:cross"); app.load() }) } }
    SRow { icon: "g:cross"; title: "설정 초기화"; subtitle: "Sober 기본값으로 되돌립니다. 지금 파일은 config.json.delayos-bak으로 남습니다."
        SButton { kind: "danger"; text: "초기화"; onClicked: resetDlg.open() } }
    SRow { icon: "g:hdd"; title: "설정 파일 위치"; subtitle: app.st.cfgPath || ""
        SButton { text: "폴더 열기"; onClicked: sys.openUrl("file://" + String(app.st.cfgPath || "").replace(/\/[^\/]*$/, "")) } }

    SHeader { text: "DelayStrap" }
    SRow { icon: "g:speaker"; title: "알림"; subtitle: "Sober 설치·업데이트가 끝나면 알림을 보냅니다(창이 뒤에 있을 때)"
        SToggle { checked: (app.st.opts || {}).notify !== "0"; onToggled: function(on) { app.call("dsback.set_opt", ["notify", on ? "1" : "0"], function() { app.load() }) } } }
    SRow { icon: "g:swap"; title: "설정 프로필"; subtitle: "DelayStrap과 Sober 설정 전체를 파일로 내보내거나 가져옵니다"
        RowLayout { spacing: 8
            SButton { text: "내보내기"; onClicked: exportDlg.open() }
            SButton { text: "가져오기"; onClicked: importDlg.open() } } }
    SRow { icon: "g:swap"; title: "처음 설정 다시 하기"; chevron: true; onClicked: { app.setUi("setupDone", false); app.wizard = true } }
    FileDialog { id: exportDlg; title: "설정 내보내기"; fileMode: FileDialog.SaveFile; defaultSuffix: "json"; nameFilters: ["DelayStrap 설정 (*.json)"]
        onAccepted: app.call("dsback.export_profile", [decodeURIComponent(selectedFile.toString().replace("file://", ""))], function(r) { toast.show(r && r.ok ? "내보냈습니다" : "완료하지 못했습니다", r && r.ok ? "g:check" : "g:cross") }) }
    FileDialog { id: importDlg; title: "설정 가져오기"; nameFilters: ["DelayStrap 설정 (*.json)"]
        onAccepted: app.call("dsback.import_profile", [decodeURIComponent(selectedFile.toString().replace("file://", ""))], function(r) {
            var n = r && r.ok ? (r.skippedCommands || 0) : 0
            toast.show(r && r.ok ? (n > 0 ? "가져왔습니다. 함께 실행할 프로그램 " + n + "개는 안전을 위해 가져오지 않았습니다." : "가져왔습니다") : ((r && r.error) || "가져오지 못했습니다"), r && r.ok ? "g:check" : "g:cross"); app.load() }) }

    SDialog {
        id: resetDlg
        parent: app.contentItem
        title: "Sober 설정 초기화"
        acceptText: "초기화"; acceptKind: "danger"
        SText { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "Sober가 다음에 시작할 때 기본 설정 파일을 새로 만듭니다. 지금 설정은 백업으로 남습니다." }
        onAccepted: { close(); app.call("dsback.reset_config", [], function(r) { toast.show(r && r.ok ? "초기화했습니다" : "완료하지 못했습니다", r && r.ok ? "g:check" : "g:cross"); app.load() }) }
    }
}
