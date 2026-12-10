// 하는 일: 설정 페이지예요 — 프리셋(저지연/균형/고화질/저사양), Sober 설정 파일(config.json)의 모든 항목, 실행 방식(MangoHud·XWayland).
// 부르는 곳: main.qml 의 페이지 Loader(files.sober), `delaystrap --settings`, 마법사 2단계(Wizard.qml).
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
    title: qsTr("설정")
    subtitle: qsTr("Sober 설정 파일(config.json)을 바꿉니다. 바꾸기 전 파일은 자동으로 백업됩니다.")
    readonly property var c: app.st.cfg || {}
    readonly property string preset: (app.st.opts || {}).preset || "latency"
    readonly property var o: app.st.opts || {}
    // MangoHud inside the sandbox needs the Flatpak extension of Sober's runtime (dsback.mangohud_info)
    readonly property var mh: app.st.mangohud || ({ available: false, ext: "", reason: "" })
    property bool mhBusy: false

    // launch.conf switches (0|1), read by the launcher on every start
    function setOpt(k, on) {
        app.call("dsback.set_opt", [k, on ? "1" : "0"], function(r) {
            if (!(r && r.ok)) toast.show(qsTr("저장하지 못했습니다"), "g:cross")
            app.load()
        })
    }
    function installMangoHud() {
        pg.mhBusy = true
        app.call("dsback.mangohud_install", [], function(r) {
            pg.mhBusy = false
            toast.show(r && r.ok ? (r.text || qsTr("MangoHud 확장을 설치했습니다")) : ((r && r.error) || qsTr("설치하지 못했습니다")), r && r.ok ? "g:check" : "g:cross")
            app.load()
        })
    }
    function setKey(k, v) {
        app.call("dsback.set_key", [k, v], function(r) {
            if (r && r.ok) app.load(); else toast.show((r && r.error) || qsTr("저장하지 못했습니다"), "g:cross")
        })
    }
    function applyPreset(p) {
        app.call("dsback.apply_preset", [p, false], function(r) {
            if (r && r.ok) { app.load(); toast.show(qsTr("프리셋을 적용했습니다"), "g:check") } else toast.show((r && r.error) || qsTr("적용하지 못했습니다"), "g:cross")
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

    SHeader { text: qsTr("프리셋") }
    RowLayout {
        Layout.fillWidth: true; spacing: 8
        Repeater {
            model: [
                { id: "latency", t: qsTr("저지연 (권장)"), d: qsTr("Vulkan, 성능 우선 그래픽, 안티앨리어싱·풀 끔, 수직 동기화 끔, GameMode") },
                { id: "balanced", t: qsTr("균형"), d: qsTr("Vulkan, Sober 기본 그래픽, 수직 동기화 끔") },
                { id: "quality", t: qsTr("고화질"), d: qsTr("Vulkan, 품질 우선 그래픽, MSAA 4x, 수직 동기화 켬") },
                { id: "potato", t: qsTr("저사양"), d: qsTr("약한 PC용: 최저 그래픽 단계, 작은 텍스처, 풀·복셀 조명 끔, 메모리 제한") }
            ]
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: 92; radius: Theme.rMd
                color: pma.containsMouse ? Theme.cardHover : Theme.card
                border.width: pg.preset === modelData.id ? 1.5 : (Theme.dark ? 0 : 1)
                border.color: pg.preset === modelData.id ? Theme.accent : "#E9E9EC"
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

    SHeader { text: qsTr("렌더링") }
    SRow { icon: "g:monitor"; title: qsTr("렌더러"); subtitle: qsTr("Vulkan이 지연이 가장 적습니다. 화면이 깨지거나 시작하지 않으면 OpenGL(레거시 렌더링)을 쓰세요.")
        SDropdown { model: ["Vulkan", qsTr("OpenGL (레거시)")]; currentIndex: pg.c.use_opengl ? 1 : 0; onActivated: function(i) { pg.setKey("use_opengl", i === 1) } } }
    SRow { icon: "g:sun"; title: qsTr("그래픽 최적화"); subtitle: qsTr("성능 = 프레임 우선, 품질 = 화질 우선")
        SDropdown { model: [qsTr("성능"), qsTr("균형"), qsTr("품질")]; currentIndex: ["performance", "balanced", "quality"].indexOf(pg.c.graphics_optimization_mode || "balanced")
                    onActivated: function(i) { pg.setKey("graphics_optimization_mode", ["performance", "balanced", "quality"][i]) } } }
    SRow { icon: "g:gamepad"; title: "GameMode"; subtitle: qsTr("게임 중 DelayOS 게임 모드: 성능 전원, 게임용 스케줄러, X3D V-Cache 코어 우선")
        SToggle { checked: !!pg.c.enable_gamemode; onToggled: function(on) { pg.setKey("enable_gamemode", on) } } }
    SRow { icon: "g:monitor"; title: "HiDPI"; subtitle: qsTr("고해상도 화면에서 선명하게(Wayland 전용)")
        SToggle { checked: !!pg.c.enable_hidpi; onToggled: function(on) { pg.setKey("enable_hidpi", on) } } }
    SRow { icon: "g:sun"; title: qsTr("FPS 제한 / 해제"); subtitle: qsTr("Roblox 설정 파일(GlobalBasicSettings_13.xml)의 최대 프레임 속도를 원하는 값으로 바꾸거나 제한을 풉니다. 수직 동기화는 실행 옵션에서 끕니다.")
        RowLayout { spacing: 8
            SButton { text: qsTr("Roblox 설정 · FPS"); onClicked: app.go("roblox") }
            SButton { text: qsTr("실행 옵션"); onClicked: app.go("deploy") } } }

    // 실행 방식: how the launcher starts Sober (launch.conf, not Sober's config.json)
    SHeader { text: qsTr("실행 방식") }
    // Without the extension the row says why and offers the install; the switch only shows when it can work.
    SRow { icon: "g:monitor"; title: qsTr("MangoHud 오버레이")
        subtitle: pg.mh.available ? qsTr("게임 화면에 FPS·프레임 시간·CPU/GPU 사용량을 보여 줍니다. Vulkan 렌더러에서만 보이고, 다음에 Roblox를 시작할 때 적용됩니다.")
                                  : (pg.mh.reason || qsTr("지금은 쓸 수 없습니다")) + (pg.mh.ext ? " " + qsTr("[설치]를 누르면 Flathub에서 받습니다(인터넷 필요).") : "")
        RowLayout { spacing: 8
            SButton { visible: !pg.mh.available && !!pg.mh.ext; text: qsTr("설치"); busy: pg.mhBusy; enabled: !pg.mhBusy; onClicked: pg.installMangoHud() }
            SToggle { visible: !!pg.mh.available; checked: !!pg.mh.available && pg.o.mangohud === "1"; onToggled: function(on) { pg.setOpt("mangohud", on) } } } }
    SRow { icon: "g:monitor"; title: qsTr("XWayland로 실행"); subtitle: qsTr("Wayland 대신 X11(XWayland)로 Roblox를 엽니다. 화면이 뜨지 않거나 창·마우스가 이상할 때 켜 보세요. HiDPI는 Wayland에서만 동작합니다.")
        SToggle { checked: pg.o.xwayland === "1"; onToggled: function(on) { pg.setOpt("xwayland", on) } } }

    SHeader { text: qsTr("게임") }
    SRow { icon: "g:web"; title: qsTr("서버 위치 표시"); subtitle: qsTr("게임에 들어갈 때 접속한 서버의 위치를 보여 줍니다")
        SToggle { checked: !!pg.c.server_location_indicator_enabled; onToggled: function(on) { pg.setKey("server_location_indicator_enabled", on) } } }
    SRow { icon: "g:power"; title: qsTr("게임을 나가면 닫기"); subtitle: qsTr("게임에서 나가면 Sober를 종료합니다")
        SToggle { checked: !!pg.c.close_on_leave; onToggled: function(on) { pg.setKey("close_on_leave", on) } } }
    SRow { icon: "g:gamepad"; title: qsTr("게임패드 권한"); subtitle: qsTr("게임에 게임패드 사용을 허용합니다")
        SToggle { checked: !!pg.c.allow_gamepad_permission; onToggled: function(on) { pg.setKey("allow_gamepad_permission", on) } } }
    SRow { icon: "g:monitor"; title: qsTr("콘솔 화면"); subtitle: qsTr("게임패드에 맞춘 콘솔용 Roblox 화면을 씁니다")
        SToggle { checked: !!pg.c.use_console_experience; onToggled: function(on) { pg.setKey("use_console_experience", on) } } }
    SRow { icon: "g:apk"; title: qsTr("모바일 홈 화면"); subtitle: qsTr("Roblox 앱의 모바일 홈 화면을 씁니다")
        SToggle { checked: !!pg.c.enable_mobile_home_screen; onToggled: function(on) { pg.setKey("enable_mobile_home_screen", on) } } }
    SRow { icon: "g:cursor"; title: qsTr("터치 모드"); subtitle: qsTr("터치스크린용 조작")
        SDropdown { model: [qsTr("끔"), qsTr("켬"), qsTr("숨김(fake-off)")]; currentIndex: ["off", "on", "fake-off"].indexOf(pg.c.touch_mode || "off")
                    onActivated: function(i) { pg.setKey("touch_mode", ["off", "on", "fake-off"][i]) } } }

    SHeader { text: qsTr("Discord 및 계정") }
    SRow { icon: "g:web"; title: qsTr("Discord 상태 표시"); subtitle: qsTr("Discord에 지금 하는 게임을 보여 줍니다")
        SToggle { checked: !!pg.c.discord_rpc_enabled; onToggled: function(on) { pg.setKey("discord_rpc_enabled", on) } } }
    SRow { icon: "g:web"; title: qsTr("Discord 참가 버튼"); subtitle: qsTr("친구가 Discord에서 바로 참가할 수 있게 합니다"); enabled: !!pg.c.discord_rpc_enabled
        SToggle { checked: !!pg.c.discord_rpc_show_join_button; onToggled: function(on) { pg.setKey("discord_rpc_show_join_button", on) } } }
    SRow { icon: "g:shield"; title: qsTr("로그인 정보를 KDE 지갑에 저장 (실험적)"); subtitle: qsTr("libsecret으로 Roblox 로그인 정보를 보관합니다")
        SToggle { checked: !!pg.c.use_libsecret; onToggled: function(on) { pg.setKey("use_libsecret", on) } } }

    SHeader { text: qsTr("설정 파일") }
    SRow { icon: "g:swap"; title: qsTr("백업에서 되돌리기"); subtitle: qsTr("마지막으로 바꾸기 전의 config.json으로 돌아갑니다"); enabled: !!app.st.hasBackup
        SButton { text: qsTr("되돌리기"); onClicked: app.call("dsback.restore_backup", [], function(r) { toast.show(r && r.ok ? qsTr("되돌렸습니다") : ((r && r.error) || qsTr("완료하지 못했습니다")), r && r.ok ? "g:check" : "g:cross"); app.load() }) } }
    SRow { icon: "g:cross"; title: qsTr("설정 초기화"); subtitle: qsTr("Sober 기본값으로 되돌립니다. 지금 파일은 config.json.delayos-bak으로 남습니다.")
        SButton { kind: "danger"; text: qsTr("초기화"); onClicked: resetDlg.open() } }
    SRow { icon: "g:hdd"; title: qsTr("설정 파일 위치"); subtitle: app.st.cfgPath || ""
        SButton { text: qsTr("폴더 열기"); onClicked: sys.openUrl("file://" + String(app.st.cfgPath || "").replace(/\/[^\/]*$/, "")) } }

    SHeader { text: "DelayStrap" }
    SRow { icon: "g:speaker"; title: qsTr("알림"); subtitle: qsTr("Sober 설치·업데이트가 끝나면(창이 뒤에 있을 때), 그리고 Roblox가 시작하지 못하면 알림을 보냅니다")
        SToggle { checked: (app.st.opts || {}).notify !== "0"; onToggled: function(on) { app.call("dsback.set_opt", ["notify", on ? "1" : "0"], function() { app.load() }) } } }
    SRow { icon: "g:swap"; title: qsTr("설정 프로필"); subtitle: qsTr("DelayStrap과 Sober 설정 전체를 파일로 내보내거나 가져옵니다")
        RowLayout { spacing: 8
            SButton { text: qsTr("내보내기"); onClicked: exportDlg.open() }
            SButton { text: qsTr("가져오기"); onClicked: importDlg.open() } } }
    SRow { icon: "g:swap"; title: qsTr("처음 설정 다시 하기"); chevron: true; onClicked: { app.setUi("setupDone", false); app.wizard = true } }
    FileDialog { id: exportDlg; title: qsTr("설정 내보내기"); fileMode: FileDialog.SaveFile; defaultSuffix: "json"; nameFilters: [qsTr("DelayStrap 설정 (*.json)")]
        onAccepted: app.call("dsback.export_profile", [decodeURIComponent(selectedFile.toString().replace("file://", ""))], function(r) { toast.show(r && r.ok ? qsTr("내보냈습니다") : qsTr("완료하지 못했습니다"), r && r.ok ? "g:check" : "g:cross") }) }
    FileDialog { id: importDlg; title: qsTr("설정 가져오기"); nameFilters: [qsTr("DelayStrap 설정 (*.json)")]
        onAccepted: app.call("dsback.import_profile", [decodeURIComponent(selectedFile.toString().replace("file://", ""))], function(r) {
            var n = r && r.ok ? (r.skippedCommands || 0) : 0
            toast.show(r && r.ok ? (n > 0 ? qsTr("가져왔습니다. 함께 실행할 프로그램 ") + n + qsTr("개는 안전을 위해 가져오지 않았습니다.") : qsTr("가져왔습니다")) : ((r && r.error) || qsTr("가져오지 못했습니다")), r && r.ok ? "g:check" : "g:cross"); app.load() }) }

    SDialog {
        id: resetDlg
        parent: app.contentItem
        title: qsTr("Sober 설정 초기화")
        acceptText: qsTr("초기화"); acceptKind: "danger"
        SText { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("Sober가 다음에 시작할 때 기본 설정 파일을 새로 만듭니다. 지금 설정은 백업으로 남습니다.") }
        onAccepted: { close(); app.call("dsback.reset_config", [], function(r) { toast.show(r && r.ok ? qsTr("초기화했습니다") : qsTr("완료하지 못했습니다"), r && r.ok ? "g:check" : "g:cross"); app.load() }) }
    }
}
