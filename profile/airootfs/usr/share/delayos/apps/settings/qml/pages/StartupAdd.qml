// 하는 일: 시작 프로그램에 앱이나 스크립트를 추가하는 페이지예요. 설치된 앱을 찾아 고르거나 스크립트 파일을 골라
// 로그인할 때 자동으로 시작되게 하고, 여기서 추가한 것은 다시 뺄 수 있어요. (12-10: KDE의 kcm_autostart 창 대신)
// 부르는 곳: 시작 프로그램 페이지의 "앱 또는 스크립트 추가" (registry.js의 startupadd).
import QtQuick
import QtQuick.Layouts
import QtCore
import DelayUI
import DelaySys
import "../controls"
import "../components"

SPage {
    id: pg
    property var apps: []
    property var added: []
    property bool loading: true
    property string filter: ""
    property string busy: ""              // the app or script being added
    function loadAdded() { win.call("sb.autostartadd.added", [], function(r) { if (Array.isArray(r)) pg.added = r }) }
    function load() {
        win.call("sb.autostartadd.apps", [], function(r) {
            pg.loading = false
            if (Array.isArray(r) && JSON.stringify(r) !== JSON.stringify(pg.apps)) pg.apps = r
        })
        loadAdded()
    }
    function refresh() { load() }
    // the rows are built once; typing only hides rows (no new list per key)
    function match(a) { var f = filter.toLowerCase(); return !f || a.name.toLowerCase().indexOf(f) >= 0 || a.id.toLowerCase().indexOf(f) >= 0 }
    readonly property int shownCount: { var n = 0; for (var i = 0; i < apps.length; i++) if (match(apps[i])) n++; return n }
    function done(r, what) {
        pg.busy = ""
        if (r && r.ok === true) win.toast(qsTr("%1을(를) 시작 프로그램에 추가했습니다").arg(what), "g:check")
        else win.toast(r && r.msg === "noexec" ? qsTr("실행할 수 없는 파일입니다. 실행 권한을 주거나 .sh, .py 스크립트를 고르세요")
                      : r && r.msg === "missing" ? qsTr("파일을 찾을 수 없습니다") : qsTr("시작 프로그램에 추가하지 못했습니다"), "g:cross")
        pg.load()
    }
    function addScript(p) {
        if (!p) return
        pg.busy = p
        win.call("sb.autostartadd.add_script", [p], function(r) { pg.done(r, p.split("/").pop()) })
    }

    // ---- 이 페이지에서 추가한 항목 (빼기)
    SHeader { visible: pg.added.length > 0; text: qsTr("추가한 항목") }
    Repeater {
        model: pg.added
        SRow {
            appIcon: modelData.script ? "" : (modelData.icon || "application-x-executable")
            icon: modelData.script ? "application-x-shellscript" : ""
            title: modelData.name; subtitle: modelData.script ? modelData.path : qsTr("앱")
            SButton { text: qsTr("제거"); onClicked: win.call("sb.autostartadd.remove", [modelData.file], function(r) {
                if (!r || r.ok !== true) win.toast(qsTr("항목을 제거하지 못했습니다"), "g:cross")
                pg.load() }) }
        }
    }

    // ---- 스크립트 추가
    SHeader { text: qsTr("스크립트") }
    SRow {
        icon: "application-x-shellscript"; title: qsTr("스크립트 추가")
        subtitle: qsTr("로그인할 때 실행할 스크립트나 프로그램 파일의 경로")
        Row { spacing: 8
            SField { id: pathField; anchors.verticalCenter: parent.verticalCenter; search: false; implicitWidth: 220
                placeholder: qsTr("/home/…/script.sh"); onAccepted: pg.addScript(text.trim()) }
            SButton { anchors.verticalCenter: parent.verticalCenter; text: qsTr("찾아보기"); onClicked: { picker.active = true; picker.item.open() } }
            SButton { anchors.verticalCenter: parent.verticalCenter; kind: "accent"; text: qsTr("추가")
                enabled: pathField.text.trim().length > 0 && pg.busy === ""; busy: pg.busy !== "" && pg.busy === pathField.text.trim()
                onClicked: pg.addScript(pathField.text.trim()) }
        }
    }
    // the portal file dialog is loaded at the first use, not with the page
    Loader {
        id: picker; active: false
        sourceComponent: Component {
            FileDialogShim {
                title: qsTr("스크립트 선택")
                nameFilters: [qsTr("스크립트 (*.sh *.bash *.py)"), qsTr("모든 파일 (*)")]
                currentFolder: StandardPaths.writableLocation(StandardPaths.HomeLocation)
                onPicked: (p) => { pathField.text = p; pg.addScript(p) }
            }
        }
    }

    // ---- 앱 추가
    SHeader { text: qsTr("앱") }
    RowLayout {
        Layout.fillWidth: true; Layout.bottomMargin: 4; spacing: 10
        SField { placeholder: qsTr("앱 검색"); implicitWidth: 260; onQueryChanged: pg.filter = query }
        Item { Layout.fillWidth: true }
        SText { text: pg.loading ? qsTr("앱 목록을 불러오는 중…") : qsTr("%1개 앱").arg(pg.shownCount); role: "sub"; font.pixelSize: 12 }
    }
    SListIn { repeater: appRep; maxRows: 10 }
    Repeater {
        id: appRep
        model: pg.apps
        SRow {
            visible: pg.match(modelData)
            appIcon: modelData.icon || "application-x-executable"
            title: modelData.name; subtitle: modelData.comment
            SButton {
                text: modelData.added ? qsTr("추가됨") : qsTr("추가"); enabled: !modelData.added && pg.busy === ""
                busy: pg.busy === modelData.file
                onClicked: { pg.busy = modelData.file; var n = modelData.name
                    win.call("sb.autostartadd.add_app", [modelData.file], function(r) { pg.done(r, n) }) }
            }
        }
    }
}
