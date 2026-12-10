// 하는 일: 바로 가기 페이지예요 — 바탕화면·시작 메뉴 아이콘, 게임 바로 가기(Place ID, 비공개 서버)를 만들어요.
// 부르는 곳: main.qml 의 페이지 Loader(files.shortcuts), 마법사 1단계(Wizard.qml).
import QtQuick
import QtQuick.Layouts
import QtQuick.Dialogs
import DelayUI
import DelaySys

// 바로 가기: start menu entry, desktop icons, extra shortcuts with their own name and icon.
// (No install folder: Sober is a Flatpak and Flatpak decides where it lives.)
Page {
    id: pg
    icon: "g:package"
    title: qsTr("바로 가기")
    subtitle: qsTr("로블록스를 쉽게 실행할 수 있는 바로 가기를 만듭니다.")
    property var s: null
    property string iconFor: ""
    function load() { app.call("dsback.shortcuts", [], function(r) { if (r && !r.error) pg.s = r }) }
    function setDesk(id, on, name, icon) { app.call("dsback.set_desktop", [id, on, name || "", icon || ""], function(r) { if (!(r && r.ok)) toast.show(qsTr("만들지 못했습니다"), "g:cross"); pg.load() }) }
    Component.onCompleted: load()

    SHeader { text: qsTr("일반") }
    GridLayout {
        Layout.fillWidth: true; columns: 2; columnSpacing: 8; rowSpacing: 8
        SRow { title: qsTr("바탕화면 아이콘"); Layout.fillWidth: true
            SToggle { checked: !!(pg.s && pg.s.main.desktop); onToggled: function(on) { if (pg.s && pg.s.main) pg.setDesk("main", on, pg.s.main.name, pg.s.main.icon) } } }
        SRow { title: qsTr("시작 메뉴 아이콘"); Layout.fillWidth: true
            SToggle { checked: !pg.s || pg.s.startMenu; onToggled: function(on) { app.call("dsback.set_start_menu", [on], function() { pg.load() }) } } }
    }

    SHeader { text: qsTr("기능 바로 가기") }
    SText { role: "sub"; Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("바탕화면에 만들어집니다. Roblox Studio는 Sober가 지원하지 않아 없습니다.") }
    GridLayout {
        Layout.fillWidth: true; columns: 2; columnSpacing: 8; rowSpacing: 8
        Repeater {
            model: [{ id: "play", t: qsTr("Roblox 실행") }, { id: "settings", t: qsTr("런처 설정") }]
            SExpander {
                id: ex
                Layout.fillWidth: true; Layout.alignment: Qt.AlignTop
                expanded: false
                title: modelData.t
                subtitle: pg.s && pg.s[modelData.id].desktop ? qsTr("바탕화면: ") + pg.s[modelData.id].name : qsTr("없음")
                readonly property var sc: pg.s ? pg.s[modelData.id] : null
                trailing: [ SToggle { checked: !!(ex.sc && ex.sc.desktop); onToggled: function(on) { pg.setDesk(modelData.id, on, nm.text, ic.text) } } ]
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 8
                    SText { role: "sub"; text: qsTr("이름") }
                    SField { id: nm; Layout.fillWidth: true; search: false; text: ex.sc ? ex.sc.name : ""
                             onAccepted: pg.setDesk(modelData.id, true, text, ic.text) }
                    SText { role: "sub"; text: qsTr("아이콘 (테마 아이콘 이름 또는 이미지 파일)") }
                    RowLayout { Layout.fillWidth: true; spacing: 8
                        SAppIcon { source: ic.text; size: 28; fallback: "delayos-delaystrap" }
                        SField { id: ic; Layout.fillWidth: true; search: false; text: ex.sc ? ex.sc.icon : "" }
                        SButton { text: qsTr("찾기"); onClicked: { pg.iconFor = modelData.id; iconDlg.target = ic; iconDlg.open() } } }
                    SButton { kind: "accent"; text: qsTr("적용"); onClicked: pg.setDesk(modelData.id, true, nm.text, ic.text) }
                }
            }
        }
    }
    SHeader { text: qsTr("게임 바로 가기") }
    Rectangle {
        Layout.fillWidth: true; Layout.preferredHeight: gcol.implicitHeight + 32; radius: Theme.rSm; color: Theme.card
        ColumnLayout {
            id: gcol
            x: 16; y: 16; width: parent.width - 32; spacing: 10
            TSegmented { id: gkind; model: [qsTr("게임"), qsTr("비공개 서버"), qsTr("서버 인스턴스")]; currentIndex: 0; onActivated: function(i) { currentIndex = i } }
            GridLayout { columns: 2; columnSpacing: 10; rowSpacing: 8; Layout.fillWidth: true
                SText { text: qsTr("이름"); role: "sub" }
                SField { id: gname; Layout.fillWidth: true; search: false; placeholder: qsTr("예: 내 최애 게임") }
                SText { visible: gkind.currentIndex !== 1; text: "Place ID"; role: "sub" }
                SField { id: gplace; visible: gkind.currentIndex !== 1; Layout.fillWidth: true; search: false; placeholder: qsTr("게임 주소의 숫자 (roblox.com/games/123456…)") }
                SText { visible: gkind.currentIndex === 1; text: qsTr("링크 또는 코드"); role: "sub" }
                SField { id: gcode; visible: gkind.currentIndex === 1; Layout.fillWidth: true; search: false; placeholder: "https://www.roblox.com/share?code=…&type=Server" }
                SText { visible: gkind.currentIndex === 2; text: qsTr("서버 ID"); role: "sub" }
                SField { id: ginst; visible: gkind.currentIndex === 2; Layout.fillWidth: true; search: false; placeholder: "gameInstanceId" } }
            RowLayout { spacing: 8
                SButton { kind: "accent"; text: qsTr("게임 실행"); onClicked: pg.addGame(false) }
                SButton { text: qsTr("바탕화면 바로 가기 만들기"); onClicked: pg.addGame(true) } }
        }
    }
    function addGame(desk) {
        // 게임 주소를 통째로 붙여 넣어도 /games/ 뒤의 숫자(Place ID)만 뽑아요
        var place = gplace.text.replace(/.*\/games\/(\d+).*/, "$1").replace(/[^0-9]/g, "")
        var kind = ["game", "private", "instance"][gkind.currentIndex]
        app.call("dsback.add_game", [gname.text, place, kind, gcode.text, ginst.text], function(r) {
            if (!(r && r.ok)) { toast.show((r && r.error) || qsTr("확인하세요"), "g:cross"); return }
            // the shortcut has the name 내 게임 shows (dsback picks one when the field was left empty)
            if (desk) app.call("dsback.game_desktop", [r.uri, r.name || gname.text || qsTr("Roblox 게임")], function(d) { toast.show(d && d.ok ? qsTr("바탕화면에 만들었습니다") : qsTr("만들지 못했습니다"), d && d.ok ? "g:check" : "g:cross") })
            else app.play(r.uri)
        })
    }

    FileDialog { id: iconDlg; property var target: null; title: qsTr("아이콘 이미지"); nameFilters: [qsTr("이미지 (*.png *.svg *.jpg)")]
        onAccepted: if (target) target.text = decodeURIComponent(selectedFile.toString().replace("file://", "")) }
}
