// 하는 일: 설정 › 앱 › 설치된 앱 페이지예요. 설치된 앱을 찾아보고, 열고, 지워요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 installed 항목(file: "Installed")을 보고 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// 앱 › 설치된 앱 (pacman + flatpak, uninstall through pkexec helper / flatpak polkit)
SPage {
    id: pg
    property var apps: []
    property bool loading: true
    property string filter: ""
    property int sortMode: 0
    property string removing: ""
    property string log: ""
    property var confirmApp: null
    function load() { loading = true; win.call("pkgs.installed_apps", [], function(r) { pg.loading = false; if (Array.isArray(r)) pg.apps = r }) }
    function refresh() { load() }
    // The rows are built for the sorted list once; typing in the search field only hides rows (it used to
    // hand the Repeater a new filtered list per key, which built every row again).
    // 주의(성능): 이걸 바꾸면 느려져요 — 검색할 때 목록을 새로 주면 줄을 전부 다시 만들어요. 줄은 그대로 두고 숨기기만 해요.
    readonly property var sorted: {
        var a = apps.slice()
        if (sortMode === 1) a.sort(function(x, y) { return y.bytes - x.bytes })
        return a
    }
    function match(x) { var f = filter.toLowerCase(); return !f || x.name.toLowerCase().indexOf(f) >= 0 || (x.pkg || "").toLowerCase().indexOf(f) >= 0 }
    readonly property int shownCount: { var n = 0; for (var i = 0; i < apps.length; i++) if (match(apps[i])) n++; return n }
    // 앱 지우기는 sys.spawn("uninstall", …)으로 따로 돌아요. 여기서 진행 글과 끝난 결과(성공/실패/취소)를 받아요.
    Connections {
        target: sys
        function onProcLine(id, line) { if (id === "uninstall") pg.log = line }
        function onProcDone(id, code) {
            if (id !== "uninstall") return
            var n = pg.removing; pg.removing = ""
            if (code === 0) { win.toast(n + qsTr(" 제거됨")); pg.load() } else if (code !== 126 && code !== 127) win.toast(qsTr("제거하지 못했습니다"), "g:cross")      // 126/127: the password prompt was cancelled
        }
    }

    RowLayout {
        Layout.fillWidth: true; Layout.bottomMargin: 8; spacing: 10
        SField { placeholder: qsTr("앱 검색"); implicitWidth: 260; onQueryChanged: pg.filter = query }
        Item { Layout.fillWidth: true }
        SText { text: qsTr("정렬 기준:"); role: "sub"; font.pixelSize: 12 }
        SDropdown { implicitWidth: 120; model: [qsTr("이름"), qsTr("크기")]; onActivated: (i) => pg.sortMode = i }
    }
    SText { text: pg.loading ? qsTr("앱 목록을 불러오는 중…") : pg.shownCount + qsTr("개 앱"); role: "sub"; Layout.bottomMargin: 4 }
    SListIn { repeater: appRep; maxRows: 10 }
    Repeater {
        id: appRep
        model: pg.sorted
        SRow {
            visible: pg.match(modelData)
            appIcon: modelData.icon || "application-x-executable"
            title: modelData.name
            subtitle: [modelData.source === "flatpak" ? "Flathub" : modelData.source === "pacman" ? (/delayos/.test(modelData.pkg || "") ? qsTr("DelayOS 저장소") : qsTr("Arch Linux 저장소")) : qsTr("사용자"), modelData.version, modelData.size].filter(function(x) { return x }).join("  ·  ")
            Row {
                spacing: 8
                SText { visible: pg.removing === modelData.name; text: pg.log; role: "sub"; width: 200; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignRight }
                SButton { text: qsTr("열기"); onClicked: sys.detach(["gtk-launch", modelData.id]) }
                SButton {
                    text: qsTr("제거"); enabled: modelData.removable && pg.removing === ""; busy: pg.removing === modelData.name
                    onClicked: { pg.confirmApp = modelData; confirm.open() }
                }
            }
        }
    }
    SDialog {
        id: confirm
        parent: pg
        title: pg.confirmApp ? qsTr("%1 제거").arg(pg.confirmApp.name) : ""
        text: qsTr("이 앱과 관련 정보가 제거됩니다. 내 파일은 그대로 남습니다.")
        acceptText: qsTr("제거"); acceptKind: "danger"
        onAccepted: {
            var a = pg.confirmApp; confirm.close()
            pg.removing = a.name; pg.log = qsTr("제거하는 중…")
            win.call("pkgs.uninstall_argv", [a.source, a.pkg, a.scope || "system"], function(argv) { sys.spawn("uninstall", argv) })
        }
    }
}
