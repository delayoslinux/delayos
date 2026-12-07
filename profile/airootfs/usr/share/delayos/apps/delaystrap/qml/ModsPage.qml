// 하는 일: 모드 페이지예요 — 마우스 커서와 사망 효과음을 바꾸고, 모드 폴더를 열거나 비워요.
// 부르는 곳: main.qml 의 페이지 Loader(files.mods), 마법사 3단계(Wizard.qml).
import QtQuick
import QtQuick.Layouts
import QtQuick.Dialogs
import DelayUI
import DelaySys

// 모드: files in Sober's asset_overlay replace the Roblox app's own assets (Sober Tips and Tricks).
// DelayOS ships only its own artwork (two cursors drawn for DelayOS); sounds come from the user's files.
// Roblox's old sounds and backgrounds are Roblox's copyrighted files, so there is no built-in "old oof".
Page {
    id: pg
    icon: "g:cursor"
    title: qsTr("모드")
    subtitle: qsTr("Roblox 클라이언트의 일부 파일을 바꿉니다. 다음에 Roblox를 시작할 때 적용됩니다.")
    property var m: ({ cursor: "default", death: "", overlayFiles: 0 })
    readonly property var cursorIds: ["default", "delayos", "dot", "file"]
    function load() { app.call("dsback.mods", [], function(r) { if (r && !r.error) pg.m = r }) }
    function done(r) { toast.show(r && r.ok ? qsTr("적용했습니다. Roblox를 다시 시작하면 바뀝니다.") : ((r && r.error) || qsTr("완료하지 못했습니다")), r && r.ok ? "g:check" : "g:cross"); load() }
    Component.onCompleted: load()

    SHeader { text: qsTr("프리셋") }
    SRow { icon: "g:cursor"; title: qsTr("마우스 커서"); subtitle: qsTr("DelayOS 커서는 DelayOS가 직접 그린 그림입니다. 내 파일은 64×64 PNG를 권장합니다.")
        SDropdown { model: [qsTr("Roblox 기본"), qsTr("DelayOS 화살표"), qsTr("DelayOS 점"), qsTr("내 PNG 파일…")]; currentIndex: Math.max(0, pg.cursorIds.indexOf(pg.m.cursor))
            onActivated: function(i) { if (i === 3) pngDlg.open(); else app.call("dsback.set_cursor", [pg.cursorIds[i], ""], pg.done) } } }
    SRow { icon: "g:speaker"; title: qsTr("사망 효과음"); subtitle: pg.m.death ? qsTr("내 파일: ") + pg.m.death : qsTr("Roblox 기본. 내 .ogg 파일로 바꿀 수 있습니다(저작권이 있는 소리는 직접 준비하세요).")
        RowLayout { spacing: 8
            SButton { text: qsTr("파일 선택"); onClicked: oggDlg.open() }
            SButton { visible: !!pg.m.death; text: qsTr("기본으로"); onClicked: app.call("dsback.set_death_sound", [""], pg.done) } } }

    SHeader { text: qsTr("관리") }
    SRow { icon: "g:hdd"; title: qsTr("모드 폴더"); subtitle: (pg.m.overlay || "") + qsTr(" · 파일 ") + (pg.m.overlayFiles || 0) + qsTr("개")
        SButton { text: qsTr("폴더 열기"); onClicked: sys.openUrl("file://" + String(pg.m.overlay || "").replace(/\/asset_overlay$/, "")) } }
    SRow { icon: "g:cross"; title: qsTr("모든 모드 지우기"); subtitle: qsTr("Roblox의 원래 파일로 돌아갑니다")
        SButton { kind: "danger"; text: qsTr("지우기"); enabled: (pg.m.overlayFiles || 0) > 0; onClicked: app.call("dsback.clear_mods", [], pg.done) } }
    SText { role: "sub"; Layout.fillWidth: true; Layout.topMargin: 8; wrapMode: Text.Wrap
        text: qsTr("에셋을 바꾸는 도구(Fleasion 등)는 Roblox 이용 약관 위반으로 계정이 제재될 수 있어 넣지 않았습니다.") }

    FileDialog { id: pngDlg; title: qsTr("커서 PNG 선택"); nameFilters: [qsTr("PNG 이미지 (*.png)")]
        onAccepted: app.call("dsback.set_cursor", ["file", decodeURIComponent(selectedFile.toString().replace("file://", ""))], pg.done) }
    FileDialog { id: oggDlg; title: qsTr("효과음 선택"); nameFilters: [qsTr("Ogg 소리 (*.ogg)")]
        onAccepted: app.call("dsback.set_death_sound", [decodeURIComponent(selectedFile.toString().replace("file://", ""))], pg.done) }
}
