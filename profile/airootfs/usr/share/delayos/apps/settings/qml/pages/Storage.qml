// 하는 일: 저장소 페이지예요. 드라이브별 사용량과 폴더 종류별 크기를 보여 주고 임시 파일·휴지통·패키지 캐시를 정리해요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 file: "Storage"를 보고 pages/Storage.qml을 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// 시스템 › 저장소
SPage {
    id: pg
    property var s: ({ drives: [], cats: [] })
    property bool loading: true
    property string cleaning: ""
    function load() { loading = true; win.call("sb.system.storage", [], function(r) { pg.loading = false; if (r && r.drives) pg.s = r }) }
    function refresh() { load() }
    // here and not in the row's button: the answer replaces the rows, and a callback made inside a row loses "win" with it
    function clean(key) { win.call("sb.system.clean", [key], function(r) { pg.cleaning = ""; if (r && r.drives) pg.s = r; if (r && r.ok !== false && !r.error) win.toast(qsTr("정리했습니다") + (r.freed ? " · " + r.freed : "")); else win.toast(qsTr("지우지 못했습니다"), "g:cross") }) }
    Connections {
        target: sys
        function onProcDone(id, code) { if (id === "clean-pkg") { pg.cleaning = ""; pg.load(); if (code === 0) win.toast(qsTr("패키지 캐시를 정리했습니다")); else if (code !== 126 && code !== 127) win.toast(qsTr("지우지 못했습니다"), "g:cross") } }
    }

    SListIn { repeater: driveRep }
    Repeater {
        id: driveRep
        model: pg.s.drives
        Rectangle {
            Layout.fillWidth: true; Layout.preferredHeight: 86; radius: Theme.rMd; color: Theme.card; border.width: 1; border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.035) : "#E9E9EC"
            ColumnLayout {
                anchors.fill: parent; anchors.margins: 16; spacing: 8
                RowLayout {
                    SIcon { name: "drive-harddisk"; size: 18; tint: Theme.text2 }
                    SText { text: (modelData.mount === "/" ? qsTr("시스템 (/)") : modelData.mount); font.weight: Font.DemiBold; Layout.fillWidth: true }
                    SText { text: modelData.used + qsTr(" 사용 / ") + modelData.size; role: "sub"; font.pixelSize: 12 }
                }
                Rectangle {
                    Layout.fillWidth: true; height: 8; radius: 4; color: Theme.sliderTrack
                    Rectangle { width: parent.width * modelData.frac; height: parent.height; radius: 4; color: modelData.frac > 0.9 ? "#E5484D" : Theme.accent }
                }
                SText { text: modelData.free + qsTr(" 남음 · ") + modelData.fs; role: "sub" }
            }
        }
    }
    SHeader { text: qsTr("공간 사용") }
    SSpinner { visible: pg.loading; size: 22; Layout.alignment: Qt.AlignHCenter }
    SListIn { repeater: catRep }
    Repeater {
        id: catRep
        model: pg.s.cats
        SRow {
            icon: ({ cache: "edit-clear-history", trash: "user-trash", pkg: "g:package", flatpak: "g:bag", docs: "folder-documents", games: "g:gamepad" })[modelData.key] || "folder"
            title: modelData.name; subtitle: modelData.size
            SButton {
                visible: modelData.key === "cache" || modelData.key === "trash" || modelData.key === "pkg"
                text: modelData.key === "trash" ? qsTr("비우기") : qsTr("정리")
                busy: pg.cleaning === modelData.key
                onClicked: {
                    pg.cleaning = modelData.key
                    if (modelData.key === "pkg") sys.spawn("clean-pkg", ["pkexec", sys.helper(), "clean-cache"])
                    else pg.clean(modelData.key)
                }
            }
        }
    }
    SHeader { text: qsTr("관련 설정") }
    SRow { icon: "g:hdd"; title: qsTr("디스크 및 볼륨"); subtitle: qsTr("파티션 및 드라이브 관리"); chevron: true; onClicked: sys.detach(["partitionmanager"]) }
}
