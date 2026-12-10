// 하는 일: 로그인 옵션 페이지예요. 내 암호 바꾸기, 자동 로그인 켜기/끄기, 화면 잠금(자리 비움 시간, 깨어날 때 암호 묻기)을 정해요.
// (12-11: KDE의 kcm_users 창 대신)
// 부르는 곳: 계정 페이지의 "로그인 옵션" (registry.js의 loginopts).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

SPage {
    id: pg
    property var st: ({ autolock: true, timeout: 5, grace: 5, resume: true })
    property string pwError: ""
    readonly property var minutes: [1, 2, 3, 5, 10, 15, 30, 60]
    readonly property var graces: [0, 5, 10, 30, 60, 300]
    function mlabel(m) { return m >= 60 && m % 60 === 0 ? qsTr("%1시간").arg(m / 60) : qsTr("%1분").arg(m) }
    function glabel(s) { return s === 0 ? qsTr("바로 암호 묻기") : s < 60 ? qsTr("%1초").arg(s) : qsTr("%1분").arg(s / 60) }
    // a saved value that is not in the list is shown as its own entry
    function withCur(l, cur) { if (l.indexOf(cur) < 0) { l = l.concat([cur]); l.sort(function(x, y) { return x - y }) } return l }
    function load() { win.call("sb.loginopts.state", [], function(r) { if (r && !r.error) pg.st = r }) }
    function refresh() { load() }
    function apply(ctl, fn, args, fail) {
        win.call(fn, args, function(r) {
            if (r && !r.error && r.ok === true) { pg.load(); return }
            win.call("sb.loginopts.state", [], function(q) { if (q && !q.error) pg.st = q; ctl.sync() })
            if (!(r && r.cancelled)) win.toast(fail, "g:cross")
        })
    }
    function openPw() {
        curPw.text = ""; newPw.text = ""; againPw.text = ""; pg.pwError = ""
        pwDlg.open()
        if (pg.st.noPass) newPw.input.forceActiveFocus(); else curPw.input.forceActiveFocus()
    }
    function savePw() {
        if (pwDlg.busy) return
        if (newPw.text === "") { pg.pwError = qsTr("새 암호를 입력하세요"); return }
        if (newPw.text !== againPw.text) { pg.pwError = qsTr("새 암호가 서로 다릅니다"); againPw.input.forceActiveFocus(); return }
        pg.pwError = ""; pwDlg.busy = true
        win.call("sb.loginopts.change_password", [curPw.text, newPw.text], function(r) {
            pwDlg.busy = false
            if (r && !r.error && r.ok === true) {
                curPw.text = ""; newPw.text = ""; againPw.text = ""
                pwDlg.close(); pg.load()
                win.toast(qsTr("암호를 바꿨습니다"), "g:check")
                return
            }
            var m = r && r.msg
            pg.pwError = m === "wrong" ? qsTr("현재 암호가 올바르지 않습니다")
                       : m === "short" ? qsTr("새 암호가 너무 짧습니다")
                       : m === "same" ? qsTr("새 암호가 이전 암호와 너무 비슷합니다")
                       : m === "weak" ? qsTr("더 복잡한 암호를 사용하세요")
                       : m === "wait" ? qsTr("암호를 바꾼 지 얼마 되지 않았습니다. 나중에 다시 시도하세요")
                       : qsTr("암호를 바꾸지 못했습니다")
            if (m === "wrong") { curPw.text = ""; curPw.input.forceActiveFocus() }
        })
    }
    Component.onCompleted: load()

    SHeader { text: qsTr("암호"); Layout.topMargin: 0 }
    SRow {
        key: "lo-password"; icon: "lock"; title: qsTr("암호")
        subtitle: pg.st.noPass ? qsTr("이 계정에는 암호가 없습니다. 암호를 만들면 로그인할 때와 잠금 화면에서 묻습니다")
                               : qsTr("계정 암호를 바꿉니다")
        SButton { text: pg.st.noPass ? qsTr("추가") : qsTr("변경"); onClicked: pg.openPw() }
    }

    SHeader { text: qsTr("자동 로그인") }
    SRow {
        key: "lo-autologin"; icon: "user"; title: qsTr("자동 로그인")
        subtitle: pg.st.live ? qsTr("라이브 세션에서는 바꿀 수 없습니다")
                : pg.st.autoNoPass ? qsTr("암호가 없는 계정이라 자동으로 로그인합니다. 암호를 만들면 다음 시작부터 꺼집니다")
                : pg.st.autoOther ? qsTr("지금은 %1 계정이 자동으로 로그인합니다").arg(pg.st.autoOther)
                : qsTr("PC를 켜면 로그인 화면 없이 이 계정으로 바로 로그인합니다")
        SToggle {
            id: autoTg
            enabled: !pg.st.live && !pg.st.autoNoPass
            checked: !!pg.st.autologin
            onToggled: (on) => pg.apply(autoTg, "sb.loginopts.set_autologin", [on], qsTr("자동 로그인을 바꾸지 못했습니다"))
        }
    }

    SHeader { text: qsTr("화면 잠금") }
    SRow {
        key: "lo-autolock"; icon: "system-lock-screen"; title: qsTr("자리를 비우면 화면 잠그기")
        subtitle: pg.st.noPass ? qsTr("암호가 없는 계정은 잠금 화면에서 Enter 키만 누르면 풀립니다")
                               : qsTr("PC를 사용하지 않은 채로 정한 시간이 지나면 화면을 잠급니다")
        SToggle {
            id: lockTg
            checked: pg.st.autolock !== false
            onToggled: (on) => pg.apply(lockTg, "sb.loginopts.set_lock", ["autolock", on], qsTr("화면 잠금을 바꾸지 못했습니다"))
        }
    }
    SRow {
        key: "lo-timeout"; icon: "chronometer"; title: qsTr("화면을 잠그기 전까지 기다릴 시간")
        enabled: pg.st.autolock !== false
        SDropdown {
            id: timeDd
            readonly property var vals: pg.withCur(pg.minutes, pg.st.timeout || 5)
            model: vals.map(function(m) { return pg.mlabel(m) })
            currentIndex: Math.max(0, vals.indexOf(pg.st.timeout || 5))
            onActivated: (i) => pg.apply(timeDd, "sb.loginopts.set_lock", ["timeout", vals[i]], qsTr("화면 잠금을 바꾸지 못했습니다"))
        }
    }
    SRow {
        key: "lo-resume"; icon: "g:moon"; title: qsTr("절전 모드에서 깨어나면 암호 묻기")
        SToggle {
            id: resumeTg
            checked: pg.st.resume !== false
            onToggled: (on) => pg.apply(resumeTg, "sb.loginopts.set_lock", ["resume", on], qsTr("화면 잠금을 바꾸지 못했습니다"))
        }
    }
    SRow {
        key: "lo-grace"; icon: "lock"; title: qsTr("잠긴 직후 암호 없이 풀 수 있는 시간")
        subtitle: qsTr("이 시간 안에는 마우스나 키보드만 움직여도 잠금이 풀립니다")
        SDropdown {
            id: graceDd
            readonly property var vals: pg.withCur(pg.graces, pg.st.grace === undefined ? 5 : pg.st.grace)
            model: vals.map(function(s) { return pg.glabel(s) })
            currentIndex: Math.max(0, vals.indexOf(pg.st.grace === undefined ? 5 : pg.st.grace))
            onActivated: (i) => pg.apply(graceDd, "sb.loginopts.set_lock", ["grace", vals[i]], qsTr("화면 잠금을 바꾸지 못했습니다"))
        }
    }

    SDialog {
        id: pwDlg; parent: pg
        title: pg.st.noPass ? qsTr("암호 만들기") : qsTr("암호 변경")
        acceptText: qsTr("저장")
        SField { id: curPw; visible: !pg.st.noPass; search: false; password: true; placeholder: qsTr("현재 암호"); Layout.fillWidth: true; implicitHeight: 34; onAccepted: newPw.input.forceActiveFocus() }
        SField { id: newPw; search: false; password: true; placeholder: qsTr("새 암호"); Layout.fillWidth: true; implicitHeight: 34; onAccepted: againPw.input.forceActiveFocus() }
        SField { id: againPw; search: false; password: true; placeholder: qsTr("새 암호 확인"); Layout.fillWidth: true; implicitHeight: 34; onAccepted: pg.savePw() }
        SText { visible: text !== ""; text: pg.pwError; color: Theme.dangerText; wrapMode: Text.Wrap; Layout.fillWidth: true }
        onAccepted: pg.savePw()
        onRejected: { curPw.text = ""; newPw.text = ""; againPw.text = ""; pg.pwError = "" }
    }
}
