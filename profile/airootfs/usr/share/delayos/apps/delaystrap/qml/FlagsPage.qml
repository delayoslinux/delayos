// 하는 일: FastFlag 편집기 페이지예요 — 쓰는 플래그 목록을 보고, 고치고, 지우고, 새로 추가하고, JSON 파일로 내보내거나 가져와요.
// 부르는 곳: main.qml 의 페이지 Loader(files.flags). 저장은 dsback.set_fflag / set_fflags / del_fflag / import_fflags / export_fflags 가 해요.
import QtQuick
import QtQuick.Layouts
import QtQuick.Dialogs
import DelayUI
import DelaySys

// Fast Flags: the "fflags" object of Sober's config.json. Since September 2025 Roblox reads only the flags
// on its allowlist; the add list offers exactly those (Sober's Tips and Tricks page lists the same set).
// A flag that is not on the list is kept (it may be the user's) and marked "무시됨".
// x.managed (dsback's flags-manifest.json): DelayStrap wrote the flag. A flag the user typed into config.json by
// hand is shown too, but 모두 삭제 leaves it alone and its 삭제 button asks first.
Page {
    id: pg
    icon: "g:terminal"
    title: qsTr("FastFlag 편집기")
    subtitle: qsTr("Roblox 엔진 옵션입니다. Roblox가 허용한 플래그만 적용되고, 나머지는 무시됩니다.")
    property var known: app.st.known || []
    property var flags: app.st.fflags || []
    property int pick: 0
    readonly property var spec: known.length ? known[pick] : null
    readonly property var managed: flags.filter(function(x) { return x.managed !== false })
    property string manualName: ""      // the hand-written flag the delete dialog is asking about

    function del(name, force) { app.call("dsback.del_fflag", [name, force], function(r) {
        if (r && !r.ok && !r.manual) toast.show(r.error || qsTr("저장하지 못했습니다"), "g:cross")
        app.load() }) }
    function path(url) { return decodeURIComponent(url.toString().replace("file://", "")) }

    function save(name, value) {
        app.call("dsback.set_fflag", [name, value], function(r) {
            if (r && r.ok) { app.load(); toast.show(r.known ? qsTr("저장했습니다") : qsTr("저장했습니다(허용 목록에 없어 무시됩니다)"), "g:check") }
            else toast.show((r && r.error) || qsTr("저장하지 못했습니다"), "g:cross")
        })
    }

    RowLayout {
        Layout.fillWidth: true; Layout.topMargin: 6; spacing: 8
        SHeader { text: qsTr("사용 중인 플래그 (") + pg.flags.length + ")"; Layout.fillWidth: true }
        SField { id: q; implicitWidth: 200; placeholder: qsTr("플래그 검색") }
        SButton { text: qsTr("가져오기"); onClicked: importDlg.open() }
        SButton { text: qsTr("내보내기"); enabled: pg.flags.length > 0; onClicked: exportDlg.open() }
        SButton { kind: "danger"; text: qsTr("모두 삭제"); enabled: pg.managed.length > 0; onClicked: clearDlg.open() }
    }
    // JSON: one object { "플래그 이름": 값 } (the form other Roblox launchers use). Import checks every entry like
    // a flag typed in below and adds to what is set; nothing that is already there is removed.
    FileDialog { id: exportDlg; title: qsTr("FastFlag 내보내기"); fileMode: FileDialog.SaveFile; defaultSuffix: "json"; nameFilters: [qsTr("FastFlag JSON (*.json)")]
        onAccepted: app.call("dsback.export_fflags", [pg.path(selectedFile)], function(r) {
            toast.show(r && r.ok ? qsTr("플래그 ") + r.count + qsTr("개를 내보냈습니다") : ((r && r.error) || qsTr("완료하지 못했습니다")), r && r.ok ? "g:check" : "g:cross") }) }
    FileDialog { id: importDlg; title: qsTr("FastFlag 가져오기"); nameFilters: [qsTr("FastFlag JSON (*.json)")]
        onAccepted: app.call("dsback.import_fflags", [pg.path(selectedFile)], function(r) {
            if (r && r.ok) {
                var t = qsTr("플래그 ") + r.count + qsTr("개를 가져왔습니다")
                if (r.ignored > 0) t += qsTr(" · 허용 목록에 없어 무시되는 것 ") + r.ignored + qsTr("개")
                if (r.skipped > 0) t += qsTr(" · 형식이 맞지 않아 뺀 것 ") + r.skipped + qsTr("개")
                toast.show(t, "g:check")
            } else toast.show((r && r.error) || qsTr("가져오지 못했습니다"), "g:cross")
            app.load() }) }
    // one click used to delete every flag at once, the user's own ones too
    SDialog {
        id: clearDlg; parent: app.contentItem; title: qsTr("플래그 모두 삭제"); acceptText: qsTr("모두 삭제"); acceptKind: "danger"
        SText { Layout.fillWidth: true; wrapMode: Text.Wrap
            text: qsTr("DelayStrap이 넣은 플래그 ") + pg.managed.length + qsTr("개를 Sober 설정에서 지웁니다. 다시 쓰려면 하나씩 다시 추가해야 합니다.")
                  + (pg.managed.length < pg.flags.length ? " " + qsTr("config.json에 직접 넣은 플래그는 그대로 둡니다.") : "") }
        onAccepted: { close(); var m = {}; pg.managed.forEach(function(x) { m[x.name] = null }); app.call("dsback.set_fflags", [m], function() { app.load() }) }
    }
    // a flag the user typed into config.json by hand: removed only after this question
    SDialog {
        id: manualDlg; parent: app.contentItem; title: qsTr("직접 넣은 플래그 삭제"); acceptText: qsTr("삭제"); acceptKind: "danger"
        SText { Layout.fillWidth: true; wrapMode: Text.Wrap
            text: pg.manualName + qsTr(" 플래그는 DelayStrap이 아니라 config.json에 직접 넣은 것입니다. 그래도 지울까요?") }
        onAccepted: { close(); pg.del(pg.manualName, true) }
    }
    SText { visible: pg.flags.length === 0; role: "sub"; text: qsTr("아직 설정한 플래그가 없습니다.") }
    // 검색 글자를 칠 때마다, 저장할 때마다 줄을 전부 새로 만들어요(플래그가 아주 많으면 느려질 수 있는 곳)
    Repeater {
        model: q.text ? pg.flags.filter(function(x) { return x.name.toLowerCase().indexOf(q.text.toLowerCase()) >= 0 }) : pg.flags
        SRow {
            icon: modelData.known ? "g:check" : "g:cross"
            iconColor: modelData.known ? Theme.success : Theme.dangerText
            title: modelData.name
            subtitle: (modelData.known ? ((pg.known.filter(function(k) { return k.name === modelData.name })[0] || {}).desc || "") : qsTr("Roblox 허용 목록에 없어 무시됩니다"))
                      + (modelData.managed === false ? qsTr(" · config.json에 직접 넣은 플래그") : "")
            RowLayout {
                spacing: 8
                SToggle { visible: typeof modelData.value === "boolean"; checked: modelData.value === true; onToggled: function(on) { pg.save(modelData.name, on) } }
                // saved when the field is left as well (Tab, a click elsewhere), not only on Enter; unchanged = nothing
                SField { visible: typeof modelData.value !== "boolean"; search: false; implicitWidth: 110; text: String(modelData.value)
                         onEditingFinished: if (text !== String(modelData.value)) pg.save(modelData.name, text) }
                SButton { icon: "g:cross"; text: qsTr("삭제"); onClicked: { if (modelData.managed === false) { pg.manualName = modelData.name; manualDlg.open() } else pg.del(modelData.name, false) } }
            }
        }
    }

    SHeader { text: qsTr("플래그 추가") }
    Rectangle {
        Layout.fillWidth: true; Layout.preferredHeight: addCol.implicitHeight + 32; radius: Theme.rSm; color: Theme.card
        ColumnLayout {
            id: addCol
            x: 16; y: 16; width: parent.width - 32; spacing: 10
            RowLayout {
                spacing: 8; Layout.fillWidth: true
                SDropdown { Layout.fillWidth: true; model: pg.known.map(function(k) { return k.name }); currentIndex: pg.pick
                            onActivated: function(i) { pg.pick = i; val.text = "" } }
                SToggle { id: boolVal; visible: pg.spec && pg.spec.type === "bool"; checked: true; onToggled: function(on) { checked = on } }
                SField { id: val; visible: pg.spec && pg.spec.type !== "bool"; search: false; implicitWidth: 110
                         placeholder: pg.spec ? pg.spec.min + "–" + pg.spec.max : "" }
                SButton { kind: "accent"; text: qsTr("추가"); enabled: !!pg.spec && (pg.spec.type === "bool" || val.text !== "")
                          onClicked: pg.save(pg.spec.name, pg.spec.type === "bool" ? boolVal.checked : val.text) }
            }
            SText { role: "sub"; Layout.fillWidth: true; wrapMode: Text.Wrap; text: pg.spec ? pg.spec.desc : "" }
            RowLayout {
                spacing: 8; Layout.fillWidth: true
                SField { id: custom; Layout.fillWidth: true; search: false; placeholder: qsTr("직접 입력: 플래그 이름") }
                SField { id: customVal; implicitWidth: 110; search: false; placeholder: qsTr("값") }
                SButton { text: qsTr("추가"); enabled: custom.text !== "" && customVal.text !== ""; onClicked: pg.save(custom.text, customVal.text) }
            }
            SText { role: "sub"; Layout.fillWidth: true; wrapMode: Text.Wrap
                text: qsTr("허용 목록: devforum.roblox.com (2025년 9월). FPS 해제(DFIntTaskSchedulerTargetFps)는 목록에 없어 동작하지 않습니다.") }
        }
    }
}
