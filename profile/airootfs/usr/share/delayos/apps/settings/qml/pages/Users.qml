// 하는 일: 다른 사용자 페이지예요. 이 PC의 계정 목록을 보여 주고, 계정 추가, 계정 유형(관리자/표준 사용자) 바꾸기,
// 다른 사람의 이름·암호 바꾸기, 계정 삭제를 해요. (12-11: KDE의 kcm_users 창 대신)
// 부르는 곳: 계정 페이지의 "다른 사용자" (registry.js의 users).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

SPage {
    id: pg
    property var st: ({ me: {}, users: [], admins: 0, live: false })
    property string openUser: ""        // login name of the account whose options are shown
    property var target: null           // the account a dialog works on
    property string dlgError: ""
    property bool addAdmin: false
    property bool addNoPass: false
    property bool delFiles: false
    readonly property bool locked: !!pg.st.live

    function load() { win.call("sb.users.state", [], function(r) { if (r && !r.error) pg.st = r }) }
    function refresh() { load() }
    function kindText(u) { return u.admin ? qsTr("관리자") : qsTr("표준 사용자") }
    function subText(u) {
        var l = [u.user, pg.kindText(u)]
        if (u.pw === "none") l.push(qsTr("암호 없음"))
        else if (u.pw === "locked") l.push(qsTr("로그인 잠김"))
        if (u.session === "active") l.push(qsTr("로그인됨"))
        else if (u.session === "closing") l.push(qsTr("로그아웃하는 중"))
        return l.join(" · ")
    }
    // why a change was refused (the backend's reason key), or the general text
    function failText(r, general) {
        var m = r && r.msg, n = pg.target ? pg.target.user : ""
        return m === "lastadmin" ? qsTr("이 PC에는 관리자가 한 명 이상 있어야 합니다")
             : m === "busy" ? qsTr("%1 계정이 로그인되어 있거나 프로그램이 실행 중입니다. 그 계정에서 로그아웃하거나 PC를 다시 시작한 뒤 시도하세요").arg(n)
             : m === "self" ? qsTr("지금 로그인한 계정에는 할 수 없습니다")
             : m === "live" ? qsTr("라이브 세션에서는 계정을 바꿀 수 없습니다")
             : m === "taken" ? qsTr("이미 사용 중인 로그인 이름입니다")
             : m === "home" ? qsTr("같은 이름의 홈 폴더가 이미 있습니다. 다른 로그인 이름을 사용하세요")
             : m === "name" ? qsTr("로그인 이름은 영문 소문자로 시작하고 영문 소문자, 숫자, -, _만 쓸 수 있습니다 (31자까지)")
             : m === "realname" ? qsTr("이름에 쓸 수 없는 문자가 있거나 너무 깁니다 ( : , = 는 쓸 수 없습니다)")
             : m === "password" ? qsTr("이 암호는 사용할 수 없습니다")
             : m === "unsupported" ? qsTr("이 계정에서는 할 수 없는 작업입니다")
             : general
    }
    // account type from a dropdown: a refused change puts the dropdown back
    function setType(dd, u, admin) {
        pg.target = u
        win.call("sb.users.set_admin", [u.user, admin], function(r) {
            if (r && !r.error && r.ok === true) { pg.load(); return }
            try { dd.sync() } catch (e) {}     // (its row may have been rebuilt by a reload meanwhile)
            if (!(r && r.cancelled)) win.toast(pg.failText(r, qsTr("계정 유형을 바꾸지 못했습니다")), "g:cross")
            pg.load()
        })
    }
    function clearFields() {
        loginField.text = ""; realField.text = ""; addPw.text = ""; addPw2.text = ""
        nameField.text = ""; newPw.text = ""; newPw2.text = ""; pg.dlgError = ""
    }

    function openAdd() {
        pg.clearFields(); pg.addAdmin = false; pg.addNoPass = false
        addDlg.open(); realField.input.forceActiveFocus()
    }
    function saveAdd() {
        if (addDlg.busy) return
        var login = loginField.text.trim(), real = realField.text.trim()
        if (!/^[a-z_][a-z0-9_-]{0,30}$/.test(login)) { pg.dlgError = pg.failText({ msg: "name" }, ""); loginField.input.forceActiveFocus(); return }
        if (!pg.addNoPass) {
            if (addPw.text === "") { pg.dlgError = qsTr("암호를 입력하세요"); addPw.input.forceActiveFocus(); return }
            if (addPw.text !== addPw2.text) { pg.dlgError = qsTr("암호가 서로 다릅니다"); addPw2.input.forceActiveFocus(); return }
        }
        pg.dlgError = ""; addDlg.busy = true
        win.call("sb.users.add_user", [login, real, pg.addAdmin, pg.addNoPass ? "" : addPw.text, pg.addNoPass], function(r) {
            addDlg.busy = false
            if (r && !r.error && r.ok === true) {
                pg.clearFields(); addDlg.close(); pg.openUser = login; pg.load()
                win.toast(qsTr("%1 계정을 추가했습니다").arg(login), "g:check")
                return
            }
            if (r && r.cancelled) return
            pg.dlgError = pg.failText(r, qsTr("계정을 추가하지 못했습니다"))
        })
    }

    function openName(u) {
        pg.clearFields(); pg.target = u; nameField.text = u.name || ""
        nameDlg.open(); nameField.input.forceActiveFocus()
    }
    function saveName() {
        if (nameDlg.busy || !pg.target) return
        var n = nameField.text.trim()
        if (n === "") { pg.dlgError = qsTr("이름을 입력하세요"); return }
        pg.dlgError = ""; nameDlg.busy = true
        win.call("sb.users.set_realname", [pg.target.user, n], function(r) {
            nameDlg.busy = false
            if (r && !r.error && r.ok === true) { nameDlg.close(); pg.load(); return }
            if (r && r.cancelled) return
            pg.dlgError = pg.failText(r, qsTr("이름을 바꾸지 못했습니다"))
        })
    }

    function openPw(u) {
        pg.clearFields(); pg.target = u
        pwDlg.open(); newPw.input.forceActiveFocus()
    }
    function savePw() {
        if (pwDlg.busy || !pg.target) return
        if (newPw.text === "") { pg.dlgError = qsTr("새 암호를 입력하세요"); newPw.input.forceActiveFocus(); return }
        if (newPw.text !== newPw2.text) { pg.dlgError = qsTr("새 암호가 서로 다릅니다"); newPw2.input.forceActiveFocus(); return }
        pg.dlgError = ""; pwDlg.busy = true
        var who = pg.target.name || pg.target.user
        win.call("sb.users.set_password", [pg.target.user, newPw.text], function(r) {
            pwDlg.busy = false
            if (r && !r.error && r.ok === true) {
                pg.clearFields(); pwDlg.close(); pg.load()
                win.toast(qsTr("%1 님의 암호를 바꿨습니다").arg(who), "g:check")
                return
            }
            if (r && r.cancelled) return
            pg.dlgError = pg.failText(r, qsTr("암호를 바꾸지 못했습니다"))
        })
    }

    function openDelete(u) {
        pg.target = u; pg.delFiles = false; pg.dlgError = ""
        delDlg.open()
    }
    function doDelete() {
        if (delDlg.busy || !pg.target) return
        var who = pg.target.name || pg.target.user, home = pg.target.home || ""
        delDlg.busy = true
        win.call("sb.users.delete_user", [pg.target.user, pg.delFiles && !!pg.target.homeStd], function(r) {
            delDlg.busy = false
            if (r && !r.error && r.ok === true) {
                delDlg.close(); pg.openUser = ""; pg.load()
                if (r.warn === "homeleft") win.toast(qsTr("계정은 삭제했지만 홈 폴더(%1)는 지우지 못했습니다").arg(home), "g:cross")
                else win.toast(qsTr("%1 계정을 삭제했습니다").arg(who), "g:check")
                return
            }
            if (r && r.cancelled) return
            pg.dlgError = pg.failText(r, qsTr("계정을 삭제하지 못했습니다"))
            pg.load()
        })
    }
    Component.onCompleted: load()

    SHeader { text: qsTr("내 계정"); Layout.topMargin: 0 }
    SRow {
        key: "us-me"
        icon: pg.st.me.avatar ? "" : "user"; appIcon: pg.st.me.avatar || ""
        title: pg.st.me.name || ""
        subtitle: pg.locked ? qsTr("라이브 세션에서는 계정을 바꿀 수 없습니다")
                : pg.st.me.admin && pg.st.admins <= 1 ? qsTr("%1 · 이 PC의 하나뿐인 관리자라서 표준 사용자로 바꿀 수 없습니다").arg(pg.st.me.user || "")
                : (pg.st.me.user || "")
        SDropdown {
            id: meDd
            enabled: !pg.locked && !pg.st.me.unlisted && !(pg.st.me.admin && pg.st.admins <= 1)
            model: [qsTr("표준 사용자"), qsTr("관리자")]
            currentIndex: pg.st.me.admin ? 1 : 0
            onActivated: (i) => {
                if (i === (pg.st.me.admin ? 1 : 0)) { meDd.sync(); return }
                // giving up the own administrator rights is asked first: only another administrator can undo it
                if (i === 0) { pg.target = pg.st.me; selfDlg.open() }
                else pg.setType(meDd, pg.st.me, true)
            }
        }
    }

    SHeader { text: qsTr("다른 사용자") }
    SRow {
        key: "us-add"; icon: "list-add"; title: qsTr("계정 추가")
        subtitle: qsTr("가족이나 이 PC를 함께 쓰는 사람의 계정을 만듭니다")
        enabled: !pg.locked
        SButton { text: qsTr("계정 추가"); onClicked: pg.openAdd() }
    }
    SListIn { repeater: userRep }
    Repeater {
        id: userRep
        model: pg.st.users
        delegate: ColumnLayout {
            id: ud
            required property var modelData
            readonly property var u: modelData
            readonly property bool shown: pg.openUser === u.user
            // the last administrator stays one (the helper refuses it too)
            readonly property bool soleAdmin: !!u.admin && pg.st.admins <= 1
            Layout.fillWidth: true; spacing: 4
            SRow {
                icon: ud.u.avatar ? "" : "user"; appIcon: ud.u.avatar || ""
                title: ud.u.name || ud.u.user; subtitle: pg.subText(ud.u)
                clickable: true
                onClicked: pg.openUser = ud.shown ? "" : ud.u.user
                SIcon { name: Qt.resolvedUrl("../glyphs/chevron-up.svg"); size: 12; rotation: ud.shown ? 0 : 180 }
            }
            SRow {
                visible: ud.shown; Layout.leftMargin: 24
                title: qsTr("계정 유형")
                subtitle: ud.soleAdmin ? qsTr("이 PC의 하나뿐인 관리자입니다") : qsTr("관리자는 앱 설치와 시스템 설정 변경을 할 수 있습니다")
                SDropdown {
                    id: typeDd
                    enabled: !pg.locked && !ud.soleAdmin
                    model: [qsTr("표준 사용자"), qsTr("관리자")]
                    currentIndex: ud.u.admin ? 1 : 0
                    onActivated: (i) => {
                        if (i === (ud.u.admin ? 1 : 0)) { typeDd.sync(); return }
                        pg.setType(typeDd, ud.u, i === 1)
                    }
                }
            }
            SRow {
                visible: ud.shown; Layout.leftMargin: 24
                title: qsTr("이름"); subtitle: ud.u.name || ""
                enabled: !pg.locked
                SButton { text: qsTr("바꾸기"); onClicked: pg.openName(ud.u) }
            }
            SRow {
                visible: ud.shown; Layout.leftMargin: 24
                title: qsTr("암호")
                subtitle: ud.u.pw === "none" ? qsTr("이 계정에는 암호가 없습니다") : qsTr("암호를 잊었을 때 새 암호를 정해 줍니다")
                enabled: !pg.locked
                SButton { text: ud.u.pw === "none" ? qsTr("암호 만들기") : qsTr("암호 재설정"); onClicked: pg.openPw(ud.u) }
            }
            SRow {
                visible: ud.shown; Layout.leftMargin: 24
                title: qsTr("계정 삭제")
                subtitle: ud.u.session ? qsTr("로그인되어 있는 계정은 삭제할 수 없습니다. 먼저 그 계정에서 로그아웃하세요")
                        : ud.soleAdmin ? qsTr("하나뿐인 관리자 계정은 삭제할 수 없습니다")
                        : qsTr("이 PC에서 계정을 지웁니다")
                enabled: !pg.locked && !ud.u.session && !ud.soleAdmin
                SButton { text: qsTr("삭제"); kind: "danger"; onClicked: pg.openDelete(ud.u) }
            }
        }
    }

    SDialog {
        id: addDlg; parent: pg; cardWidth: 440
        title: qsTr("계정 추가")
        text: qsTr("로그인 이름은 나중에 바꿀 수 없습니다.")
        acceptText: qsTr("추가")
        SField { id: realField; search: false; placeholder: qsTr("이름 (예: 홍길동)"); Layout.fillWidth: true; implicitHeight: 34; onAccepted: loginField.input.forceActiveFocus() }
        SField { id: loginField; search: false; placeholder: qsTr("로그인 이름 (영문 소문자와 숫자, 예: gildong)"); Layout.fillWidth: true; implicitHeight: 34
            onAccepted: { if (pg.addNoPass) pg.saveAdd(); else addPw.input.forceActiveFocus() } }
        SField { id: addPw; visible: !pg.addNoPass; search: false; password: true; placeholder: qsTr("암호"); Layout.fillWidth: true; implicitHeight: 34; onAccepted: addPw2.input.forceActiveFocus() }
        SField { id: addPw2; visible: !pg.addNoPass; search: false; password: true; placeholder: qsTr("암호 확인"); Layout.fillWidth: true; implicitHeight: 34; onAccepted: pg.saveAdd() }
        RowLayout {
            Layout.fillWidth: true; spacing: 12
            ColumnLayout {
                Layout.fillWidth: true; spacing: 1
                SText { text: qsTr("암호 없이 만들기"); Layout.fillWidth: true }
                SText { text: qsTr("로그인할 때 암호를 묻지 않습니다. 암호는 나중에 만들 수 있습니다"); role: "sub"; wrapMode: Text.Wrap; Layout.fillWidth: true }
            }
            SToggle { checked: pg.addNoPass; showLabel: false; onToggled: (on) => { pg.addNoPass = on; if (on) { addPw.text = ""; addPw2.text = "" } } }
        }
        RowLayout {
            Layout.fillWidth: true; spacing: 12
            ColumnLayout {
                Layout.fillWidth: true; spacing: 1
                SText { text: qsTr("관리자"); Layout.fillWidth: true }
                SText { text: qsTr("앱 설치와 시스템 설정 변경을 할 수 있습니다"); role: "sub"; wrapMode: Text.Wrap; Layout.fillWidth: true }
            }
            SToggle { checked: pg.addAdmin; showLabel: false; onToggled: (on) => pg.addAdmin = on }
        }
        SText { visible: text !== ""; text: pg.dlgError; color: Theme.dangerText; wrapMode: Text.Wrap; Layout.fillWidth: true }
        onAccepted: pg.saveAdd()
        onRejected: pg.clearFields()
    }

    SDialog {
        id: nameDlg; parent: pg
        title: qsTr("이름 바꾸기")
        text: pg.target ? qsTr("%1 계정의 이름입니다. 로그인 화면에 표시됩니다.").arg(pg.target.user) : ""
        acceptText: qsTr("저장")
        SField { id: nameField; search: false; placeholder: qsTr("이름"); Layout.fillWidth: true; implicitHeight: 34; onAccepted: pg.saveName() }
        SText { visible: text !== ""; text: pg.dlgError; color: Theme.dangerText; wrapMode: Text.Wrap; Layout.fillWidth: true }
        onAccepted: pg.saveName()
        onRejected: pg.clearFields()
    }

    SDialog {
        id: pwDlg; parent: pg; cardWidth: 440
        title: pg.target && pg.target.pw === "none" ? qsTr("암호 만들기") : qsTr("암호 재설정")
        text: pg.target ? qsTr("%1 님의 새 암호를 정합니다. 이전 암호로 잠가 둔 저장된 암호(KDE 지갑)는 새 암호로 열리지 않을 수 있습니다.").arg(pg.target.name || pg.target.user) : ""
        acceptText: qsTr("저장")
        SField { id: newPw; search: false; password: true; placeholder: qsTr("새 암호"); Layout.fillWidth: true; implicitHeight: 34; onAccepted: newPw2.input.forceActiveFocus() }
        SField { id: newPw2; search: false; password: true; placeholder: qsTr("새 암호 확인"); Layout.fillWidth: true; implicitHeight: 34; onAccepted: pg.savePw() }
        SText { visible: text !== ""; text: pg.dlgError; color: Theme.dangerText; wrapMode: Text.Wrap; Layout.fillWidth: true }
        onAccepted: pg.savePw()
        onRejected: pg.clearFields()
    }

    SDialog {
        id: delDlg; parent: pg; cardWidth: 460
        title: pg.target ? qsTr("%1 계정을 삭제할까요?").arg(pg.target.name || pg.target.user) : ""
        text: !pg.target ? ""
            : pg.delFiles && pg.target.homeStd ? qsTr("%1 계정과 홈 폴더(%2)의 모든 파일을 삭제합니다. 문서, 사진, 앱 설정이 모두 사라지며 되돌릴 수 없습니다.").arg(pg.target.user).arg(pg.target.home)
            : qsTr("%1 계정만 삭제합니다. 홈 폴더(%2)의 파일은 지우지 않고 그대로 두며, 삭제한 뒤에는 관리자만 열 수 있습니다.").arg(pg.target.user).arg(pg.target.home)
        acceptText: qsTr("삭제"); acceptKind: "danger"
        RowLayout {
            Layout.fillWidth: true; spacing: 12
            enabled: !!(pg.target && pg.target.homeStd)
            opacity: enabled ? 1 : 0.5
            ColumnLayout {
                Layout.fillWidth: true; spacing: 1
                SText { text: qsTr("홈 폴더와 파일도 삭제"); Layout.fillWidth: true }
                SText { text: pg.target && !pg.target.homeStd ? qsTr("이 계정의 홈 폴더는 여기서 지울 수 없습니다") : qsTr("끄면 파일을 그대로 둡니다"); role: "sub"; wrapMode: Text.Wrap; Layout.fillWidth: true }
            }
            SToggle { checked: pg.delFiles; showLabel: false; onToggled: (on) => pg.delFiles = on }
        }
        SText { visible: text !== ""; text: pg.dlgError; color: Theme.dangerText; wrapMode: Text.Wrap; Layout.fillWidth: true }
        onAccepted: pg.doDelete()
        onRejected: pg.dlgError = ""
    }

    SDialog {
        id: selfDlg; parent: pg; cardWidth: 440
        title: qsTr("내 계정을 표준 사용자로 바꿀까요?")
        text: qsTr("앱 설치나 시스템 설정 변경을 할 때마다 다른 관리자의 암호가 필요해집니다. 다시 관리자가 되려면 다른 관리자가 바꿔 줘야 합니다.")
        acceptText: qsTr("바꾸기")
        onAccepted: { selfDlg.close(); pg.setType(meDd, pg.st.me, false) }
        onRejected: meDd.sync()
    }
}
