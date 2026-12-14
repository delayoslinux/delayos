// 하는 일: 설정 › 계정 페이지예요. 내 이름과 사진을 보여 주고 바꿀 수 있어요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 accounts 항목(file: "Accounts")을 보고 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../components"
import "../controls"

// 계정 (AccountsService; 다른 사용자 = Users.qml, 암호·로그인 = LoginOptions.qml)
SPage {
    id: pg
    property var me: win.me
    function refresh() { reload() }
    function reload() { win.call("sb.accounts.me", [], function(r) { if (r && !r.error) { win.me = r; pg.me = r } }) }

    RowLayout {
        Layout.fillWidth: true; Layout.bottomMargin: 14; spacing: 18
        Rectangle {
            width: 84; height: 84; radius: 42; color: Theme.dark ? "#3A3A3F" : "#DADDE3"
            SText { anchors.centerIn: parent; text: (pg.me.name || "?").charAt(0).toUpperCase(); font.pixelSize: 34; font.weight: Font.DemiBold; color: Theme.text2; visible: !av.visible }
            // the file's time in the URL: a changed picture (same path) is loaded again, an unchanged one is not
            // reloaded at every visit of the page (Date.now() did that); the new one fades in
            // 사진 주소 끝에 파일이 바뀐 시간을 붙여요. 경로가 같아도 사진이 바뀌면 새로 읽게 하려는 거예요.
            Image { id: av; anchors.fill: parent; source: pg.me.avatar ? "file://" + pg.me.avatar + "?" + (pg.me.avatarRev || 0) : ""; visible: status === Image.Ready; fillMode: Image.PreserveAspectCrop; sourceSize: Qt.size(168, 168); cache: false }
            SSwapIn { target: av; value: pg.me.avatarRev }
            RoundCorners { visible: av.visible; r: 42; bg: Theme.windowBg }
        }
        ColumnLayout { spacing: 3
            SText { text: pg.me.name || ""; font.pixelSize: 20; font.weight: Font.DemiBold }
            SText { text: pg.me.user ? pg.me.user + " · " + pg.me.kind : ""; role: "sub"; font.pixelSize: 13 } }
        Item { Layout.fillWidth: true }
    }
    SHeader { text: qsTr("사용자 정보"); Layout.topMargin: 0 }
    SRow {
        icon: "user"; title: qsTr("이름"); subtitle: pg.me.name || ""
        SButton { text: qsTr("바꾸기"); onClicked: { nameDlg.open(); nameField.text = pg.me.name || ""; nameField.input.selectAll(); nameField.input.forceActiveFocus() } }
    }
    SRow {
        icon: "camera-photo"; title: qsTr("사진"); subtitle: qsTr("로그인 화면과 시작 메뉴에 표시됩니다")
        SButton { text: qsTr("파일 찾아보기"); onClicked: { picker.active = true; picker.item.open() } }
    }
    SHeader { text: qsTr("계정 설정") }
    SRow { icon: "lock"; title: qsTr("로그인 옵션"); subtitle: qsTr("암호 변경, 자동 로그인, 화면 잠금"); chevron: true; onClicked: pg.navigate("loginopts") }
    SRow { icon: "system-users"; title: qsTr("다른 사용자"); subtitle: (pg.me.others && pg.me.others.length ? pg.me.others.join(", ") : qsTr("이 PC를 쓰는 다른 사람 추가")); chevron: true; onClicked: pg.navigate("users") }
    SRow { icon: "user-identity"; title: qsTr("온라인 계정"); subtitle: qsTr("Google, Nextcloud 등"); chevron: true; onClicked: sys.detach(["kcmshell6", "kcm_kaccounts"]) }

    SDialog {
        id: nameDlg; parent: pg
        title: qsTr("이름 바꾸기"); acceptText: qsTr("저장")
        SField { id: nameField; search: false; Layout.fillWidth: true; implicitHeight: 34; onAccepted: nameDlg.accepted() }
        onAccepted: {
            var n = nameField.text.trim()
            if (!n || busy) return
            busy = true
            win.call("sb.accounts.set_realname", [n], function(r) {
                nameDlg.busy = false; nameDlg.close(); pg.reload()
                if (!r || r.error || r.ok === false) win.toast(qsTr("이름을 바꾸지 못했습니다"), "g:cross")
            })
        }
    }
    // the portal file dialog (QtQuick.Dialogs) is loaded at the first use, not with the page
    // 주의(성능): 이걸 바꾸면 느려져요 — 파일 고르기 창은 처음 누를 때만 불러와요. 미리 만들면 페이지가 늦게 떠요.
    Loader {
        id: picker; active: false
        sourceComponent: Component {
            FileDialogShim {
                onPicked: (p) => win.call("sb.accounts.set_avatar", [p], function(r) {
                    pg.reload()
                    // (the picture is converted to a 256 px PNG first: a file Qt cannot read, or a huge one, is refused)
                    if (r && r.ok) win.toast(qsTr("사진을 바꿨습니다"))
                    else win.toast(r && r.msg === "too large" ? qsTr("사진 파일이 너무 큽니다") : r && r.msg === "unreadable" ? qsTr("이 사진 형식은 읽을 수 없습니다") : qsTr("사진을 바꾸지 못했습니다"), "g:cross")
                })
            }
        }
    }
}
