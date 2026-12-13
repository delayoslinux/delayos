// 하는 일: 연동 기능 페이지예요 — 서버 위치, 플레이 기록·알림, Discord 표시, Roblox 와 함께 켤 프로그램 목록.
// 부르는 곳: main.qml 의 페이지 Loader(files.integr). dsback.set_key / set_opt / integrations / set_integrations 를 써요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// 연동 기능: what Sober itself offers (Discord Rich Presence, server location popup) plus programs that
// start together with Roblox. Features that would need the Roblox login cookie, an input remapper or a
// resident tracker are not here (docs/ko/delaystrap.md, "하지 않는 것").
Page {
    id: pg
    icon: "g:web"
    title: qsTr("연동 기능")
    subtitle: qsTr("Roblox와 함께 동작하는 기능입니다.")
    readonly property var c: app.st.cfg || {}
    readonly property var o: app.st.opts || {}
    property var cmds: []
    function setOpt(k, on) { app.call("dsback.set_opt", [k, on ? "1" : "0"], function(r) { if (!(r && r.ok)) toast.show(qsTr("저장하지 못했습니다"), "g:cross"); app.load() }) }
    function setKey(k, v) { app.call("dsback.set_key", [k, v], function(r) { if (r && r.ok) app.load(); else toast.show((r && r.error) || qsTr("저장하지 못했습니다"), "g:cross") }) }
    function saveCmds() { app.call("dsback.set_integrations", [pg.cmds], function(r) { toast.show(r && r.ok ? qsTr("저장했습니다") : qsTr("저장하지 못했습니다"), r && r.ok ? "g:check" : "g:cross") }) }
    Component.onCompleted: app.call("dsback.integrations", [], function(r) { if (Array.isArray(r)) pg.cmds = r })

    SHeader { text: qsTr("활동") }
    SRow { icon: "g:web"; title: qsTr("서버 위치 보기"); subtitle: qsTr("게임에 들어가면 접속한 서버의 위치를 알려 줍니다(Sober 기능)")
        SToggle { checked: !!pg.c.server_location_indicator_enabled; onToggled: function(on) { pg.setKey("server_location_indicator_enabled", on) } } }
    SRow { icon: "g:power"; title: qsTr("게임을 나가면 Sober 닫기"); subtitle: qsTr("끄면 게임에서 나와도 Roblox 앱 화면에 머뭅니다")
        SToggle { checked: !!pg.c.close_on_leave; onToggled: function(on) { pg.setKey("close_on_leave", on) } } }

    // 플레이 기록: launch.conf options (dsback.set_opt), read by the log watcher and by 홈's 최근 플레이
    SHeader { text: qsTr("플레이 기록") }
    SRow { icon: "g:gamepad"; title: qsTr("최근 플레이 기록"); subtitle: qsTr("홈에 최근에 플레이한 게임과 플레이 시간을 보여 줍니다")
        SToggle { checked: pg.o.history !== "0"; onToggled: function(on) { pg.setOpt("history", on) } } }
    SRow { icon: "g:web"; title: qsTr("게임 이름 가져오기"); subtitle: qsTr("roblox.com에 장소 번호를 보내 공개된 게임 이름을 물어봅니다. 끄면 '장소 번호'로만 보입니다"); enabled: pg.o.history !== "0"
        SToggle { checked: pg.o.history_names !== "0"; onToggled: function(on) { pg.setOpt("history_names", on) } } }
    SRow { icon: "g:speaker"; title: qsTr("게임 참가·나가기 알림"); subtitle: qsTr("게임에 들어가거나 나올 때 바탕 화면 알림으로 알려 줍니다")
        SToggle { checked: pg.o.notify_join === "1"; onToggled: function(on) { pg.setOpt("notify_join", on) } } }

    SHeader { text: "Discord" }
    SRow { icon: "g:web"; title: qsTr("게임 활동 표시 (Rich Presence)"); subtitle: qsTr("Discord 프로필에 지금 하는 게임을 보여 줍니다(Sober 기능, Discord 앱 필요)")
        SToggle { checked: !!pg.c.discord_rpc_enabled; onToggled: function(on) { pg.setKey("discord_rpc_enabled", on) } } }
    SRow { icon: "g:web"; title: qsTr("참가 허용"); subtitle: qsTr("친구가 Discord에서 [참가] 버튼으로 같은 서버에 들어올 수 있습니다"); enabled: !!pg.c.discord_rpc_enabled
        SToggle { checked: !!pg.c.discord_rpc_show_join_button; onToggled: function(on) { pg.setKey("discord_rpc_show_join_button", on) } } }
    Rectangle {     // preview of what Discord shows (Sober decides the actual fields)
        visible: !!pg.c.discord_rpc_enabled
        Layout.fillWidth: true; Layout.maximumWidth: 420; Layout.preferredHeight: 92; radius: Theme.rMd; color: "#232428"
        RowLayout { anchors.fill: parent; anchors.margins: 14; spacing: 12
            Rectangle { width: 60; height: 60; radius: Theme.rMd; color: "#2B2D31"; SAppIcon { anchors.centerIn: parent; source: "delayos-delaystrap"; size: 40 } }
            ColumnLayout { spacing: 2; Layout.fillWidth: true
                SText { text: qsTr("Roblox 하는 중"); color: "white"; font.weight: Font.DemiBold }
                SText { text: qsTr("게임 이름"); color: "#B5BAC1"; font.pixelSize: 12 }
                SText { text: qsTr("00:12 경과"); color: "#B5BAC1"; font.pixelSize: 12 }
                Rectangle { visible: !!pg.c.discord_rpc_show_join_button; width: 64; height: 22; radius: Theme.rXs; color: "#4E5058"
                    SText { anchors.centerIn: parent; text: qsTr("참가"); color: "white"; font.pixelSize: 11 } } } }
    }

    SHeader { text: qsTr("사용자 정의 연동 기능") }
    SText { role: "sub"; Layout.fillWidth: true; wrapMode: Text.Wrap
        text: qsTr("Roblox를 시작할 때 함께 실행할 명령입니다(한 줄에 하나). 예: obs --startreplaybuffer") }
    Repeater {
        model: pg.cmds
        SRow { icon: "g:terminal"; title: modelData
            SButton { text: qsTr("삭제"); onClicked: { var a = pg.cmds.slice(); a.splice(index, 1); pg.cmds = a; pg.saveCmds() } } }
    }
    RowLayout { Layout.fillWidth: true; spacing: 8
        SField { id: newCmd; Layout.fillWidth: true; search: false; placeholder: qsTr("명령 추가"); onAccepted: addBtn.clicked() }
        SButton { id: addBtn; kind: "accent"; text: qsTr("추가"); enabled: newCmd.text.trim() !== ""
                  onClicked: { pg.cmds = pg.cmds.concat([newCmd.text.trim()]); newCmd.text = ""; pg.saveCmds() } } }
}
