// 하는 일: 시스템 페이지예요 (설정을 켜면 처음 보이는 화면). PC 이름과 모델, 업데이트 상태, 하위 페이지로 가는 줄을 보여 줘요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 file: "System"을 보고 pages/System.qml을 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../components"
import "../controls"

// 시스템: device header + rename, update status, category rows (pattern from §8.2 "System").
SPage {
    id: pg
    property var info: ({})
    property string updText: qsTr("아직 확인하지 않음")
    Appearance { id: ap }
    // 주의(성능): 이걸 바꾸면 느려져요 — 설정을 켤 때마다 도는 곳이에요. 파일만 읽는 가벼운 호출만 둬요.
    function refresh() {
        win.call("sb.system.device", [], function(r) { if (r && !r.error) pg.info = r })
        win.call("sb.system.update_status", [], function(r) { if (r && r.text) pg.updText = r.text })
        ap.load()
    }
    function openRename() { renameDlg.open(); renameErr.text = ""; renameField.text = pg.info.hostname || ""; renameField.input.selectAll(); renameField.input.forceActiveFocus() }

    // device header: desktop thumbnail, PC name, model, rename link
    RowLayout {
        Layout.fillWidth: true
        spacing: 22
        PreviewThumb {
            Layout.preferredWidth: 178; Layout.preferredHeight: 110
            width: 178; height: 110; radius: Theme.rMd
            wallpaper: ap.thumb(ap.cur, Theme.dark); dark: Theme.dark; taskbar: ap.st.layout === "taskbar"
        }
        ColumnLayout {
            spacing: 3
            Layout.alignment: Qt.AlignVCenter
            SText { text: pg.info.hostname || "…"; font.pixelSize: 20; font.weight: Font.DemiBold }
            SText { text: pg.info.model || ""; role: "sub"; font.pixelSize: 13 }
            SText {
                Layout.topMargin: 3
                property string key: "rename"          // search: "PC 이름 바꾸기", 정보 › 이름 바꾸기
                function highlight() { pg.openRename() }
                text: qsTr("이름 바꾸기"); color: rnMa.containsMouse ? Qt.lighter(Theme.accentText, 1.15) : Theme.accentText; font.pixelSize: 13
                MouseArea { id: rnMa; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, rnMa); anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pg.openRename() }
            }
        }
        Item { Layout.fillWidth: true }
    }
    // update status (plain block under the header, as in the reference)
    Item {
        Layout.topMargin: 23; Layout.bottomMargin: 26
        implicitWidth: updRow.implicitWidth + 20; implicitHeight: 46
        Rectangle { anchors.fill: parent; anchors.leftMargin: -8; radius: Theme.rSm; color: um.containsMouse ? Theme.hover : "transparent" }
        Row {
            id: updRow
            anchors.verticalCenter: parent.verticalCenter
            spacing: 12
            Rectangle {
                width: 34; height: 34; radius: Theme.rSm; anchors.verticalCenter: parent.verticalCenter
                color: Theme.dark ? "#2B2E37" : "#EAEAED"
                Image { anchors.centerIn: parent; width: 20; height: 20; sourceSize: Qt.size(40, 40); source: win.navIcon("update") }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                SText { text: qsTr("업데이트 및 드라이버"); font.weight: Font.DemiBold }
                SText { text: pg.updText; role: "sub" }
            }
        }
        MouseArea { id: um; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, um); anchors.fill: parent; anchors.leftMargin: -8; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pg.navigate("update") }
    }
    SRow { key: "display"; icon: "g:monitor"; title: qsTr("디스플레이"); subtitle: qsTr("해상도, 배율, 새로 고침 빈도, 야간 모드"); chevron: true; onClicked: pg.navigate("display") }
    SRow { icon: "audio-volume-high"; title: qsTr("소리"); subtitle: qsTr("볼륨, 출력 및 입력 장치"); chevron: true; onClicked: pg.navigate("sound") }
    SRow { icon: "notifications"; title: qsTr("알림"); subtitle: qsTr("앱 알림, 방해 금지"); chevron: true; onClicked: pg.navigate("notifications") }
    SRow { icon: "battery-full"; title: qsTr("전원 및 배터리"); subtitle: qsTr("전원 모드, 게임 모드, 화면 및 절전"); chevron: true; onClicked: pg.navigate("power") }
    SRow { icon: "drive-harddisk"; title: qsTr("저장소"); subtitle: qsTr("사용 공간, 임시 파일 정리"); chevron: true; onClicked: pg.navigate("storage") }
    SRow { icon: "configure"; title: qsTr("도구"); subtitle: qsTr("시스템 옵션, DNS 서버, 업데이트 문제 해결"); chevron: true; onClicked: pg.navigate("tools") }
    SRow { icon: "preferences-desktop-accessibility"; title: qsTr("접근성"); subtitle: qsTr("텍스트 크기, 돋보기, 색 필터, 키보드"); chevron: true; onClicked: pg.navigate("accessibility") }
    SRow { icon: "view-refresh"; title: qsTr("복구"); subtitle: qsTr("이 PC 초기화, 고급 시작 옵션, 시스템 스냅샷"); chevron: true; onClicked: pg.navigate("recovery") }
    SRow { icon: "help-about"; title: qsTr("정보"); subtitle: qsTr("장치 사양, PC 이름 바꾸기, DelayOS 버전"); chevron: true; onClicked: pg.navigate("about") }

    SDialog {
        id: renameDlg
        parent: pg
        title: qsTr("PC 이름 바꾸기")
        text: qsTr("문자, 숫자, 하이픈(-)을 사용할 수 있습니다. 네트워크에서 이 이름으로 보입니다.")
        acceptText: qsTr("이름 바꾸기")
        SField { id: renameField; search: false; Layout.fillWidth: true; implicitHeight: 34; onAccepted: renameDlg.accepted(); onTextChanged: renameErr.text = "" }
        SText { id: renameErr; visible: text !== ""; color: Theme.dangerText; wrapMode: Text.Wrap; Layout.fillWidth: true; font.pixelSize: 13 }
        onAccepted: {
            // (a Korean name became "--PC": hostnamectl took that for an option and the page only said it failed)
            // 영문·숫자·하이픈만 남기고, 앞뒤 하이픈은 떼고, 63자로 잘라요 (PC 이름 규칙).
            var n = renameField.text.trim().replace(/[^A-Za-z0-9-]/g, "-").replace(/^-+|-+$/g, "").substr(0, 63)
            if (!n && renameField.text.trim() !== "") { renameErr.text = qsTr("영문, 숫자, 하이픈(-)만 쓸 수 있습니다"); return }
            if (!n || busy) return
            busy = true
            win.call("sb.system.rename", [n], function(r) {
                renameDlg.busy = false; renameDlg.close()
                if (r && r.ok) { pg.info = Object.assign({}, pg.info, { hostname: n }); win.toast(qsTr("PC 이름을 바꿨습니다")) }
                else win.toast(qsTr("PC 이름을 바꾸지 못했습니다"), "g:cross")
            })
        }
    }
}
