// 하는 일: 잠금 화면이에요 (시계, 날짜, 사용자, 암호 칸).
// 부르는 곳: kscreenlocker_greet 이 불러요. pacman 훅 etc/pacman.d/hooks/66-delay-lockscreen.hook 이
//           Plasma 의 LockScreen.qml 자리에 이 파일을 덮어 설치해요.
// DelayOS lock screen (kscreenlocker_greet), installed over Plasma's LockScreen.qml by the pacman
// hook 66-delay-lockscreen.hook. Same look as the SDDM greeter
// (/usr/share/sddm/themes/delayos/Main.qml, ui-spec §1): wallpaper blurred 40 px + 30 % black,
// clock 72 px Light, Korean date, 88 px avatar, name 20 px Semibold, 280×40 password field,
// accent #4D6BFE. All text Korean.
//
// kscreenlocker gives this file: `authenticator` (PAM: password, and fingerprint/smartcard as
// non-interactive methods running next to it), `kscreenlocker_userName`,
// `kscreenlocker_userImage`, and reads the properties `notification`, `viewVisible` and the
// signals below from the root item (same contract as Plasma's own LockScreen.qml).
import QtQuick
import QtQuick.Effects
import org.kde.kirigami as Kirigami
import org.kde.plasma.private.sessions as Sessions
import "file:///usr/lib/qt6/qml/DelayUI/Tr.js" as Tr

Item {
    id: root
    // KDE's animation speed (DelayOS default 0.25 = 1; 0 on the potato tier, in 게이밍 and 최소 mode): every
    // duration below is scaled by it, so the lock screen is instant where the desktop is
    readonly property real motion: Kirigami.Units.longDuration <= 1 ? 0 : Math.min(2, Kirigami.Units.longDuration / 50)
    function ms(d) { return Math.round(d * motion) }

    // ---- contract with kscreenlocker (do not rename) ----
    property bool debug: false
    property string notification
    signal clearPassword()
    signal notificationRepeated()
    property bool viewVisible: false

    implicitWidth: 800
    implicitHeight: 600

    // ---- look ----
    readonly property color accent: "#4D6BFE"
    readonly property string fontFamily: "Inter"
    readonly property string iconDir: "file:///usr/share/icons/DelayOS/symbolic/actions/"
    readonly property string userName: typeof kscreenlocker_userName !== "undefined" ? kscreenlocker_userName : ""
    readonly property string userImage: typeof kscreenlocker_userImage !== "undefined" && kscreenlocker_userImage !== ""
                                        ? "file://" + kscreenlocker_userImage.split("/").map(encodeURIComponent).join("/") : ""

    // ---- state ----
    property bool uiVisible: false         // clock only until a key or the mouse is used
    property bool failed: false
    property bool busy: false              // a password is being checked
    property bool noPassword: false        // unlocked without a prompt (account without password): one button
    property string pendingPassword: ""
    property string info: ""               // messages of the authenticators (fingerprint reader ...)
    // The account is locked after five wrong passwords for five minutes (pam_faillock, DelayOS policy:
    // /etc/security/faillock.conf, docs/bughunt/area-b.md). PAM says so before it asks for the password;
    // the failure that follows used to wipe that message and show "암호가 올바르지 않습니다" for the right
    // password too. It stays up until an attempt goes through without it.
    property string lockMsg: ""
    // After a lockout ended, the PAM conversation that is waiting was begun while the account was locked:
    // pam_faillock's preauth had already failed it, so the first correct password was refused once (the
    // right password then clears the tally; no failure is counted). An attempt typed into such a
    // conversation (one that showed the lock message) is sent once more in a fresh conversation, unless
    // that one says the account is still locked. Ending the old conversation first is not an option:
    // an aborted conversation counts as a failed login.
    property string retryPw: ""          // the password of an attempt made in a "locked" conversation
    property string pendingRetry: ""     // to be sent when the fresh conversation asks for it

    function ko(msg) {
        // PAM modules talk English; the common fingerprint/password lines in Korean
        if (!msg) return ""
        var m = String(msg).trim()
        var l = m.toLowerCase()
        if (l.indexOf("password") === 0) return ""
        if (l.indexOf("place your") === 0 || l.indexOf("swipe your") === 0 || l.indexOf("scan your") === 0)
            return Tr.t("지문 인식기에 손가락을 대세요")
        if (l.indexOf("failed to match") === 0 || l.indexOf("fingerprint") >= 0 && l.indexOf("fail") >= 0)
            return Tr.t("지문이 일치하지 않습니다")
        if (l.indexOf("remove your finger") >= 0) return Tr.t("손가락을 뗐다가 다시 대세요")
        if (l.indexOf("authentication fail") >= 0 || l.indexOf("unlocking failed") >= 0) return Tr.t("암호가 올바르지 않습니다. 다시 시도하세요.")
        // pam_faillock says it in two lines: "The account is locked due to 3 failed logins." and
        // "(9 minutes left to unlock)"; with ko_KR "로그인에 3번 실패하여 계정이 잠겼습니다." and
        // "(잠금 해제까지 9분 남았습니다)"
        var left = m.match(/(\d+)\s*(?:minutes?|분)/i)
        if (l.indexOf("too many") >= 0 || l.indexOf("account is locked") >= 0 || l.indexOf("temporarily locked") >= 0
            || /계정.*잠|잠겼|잠금/.test(m) || (left && lockMsg !== "")) {
            lockMsg = left ? Tr.t("암호를 여러 번 틀려서 계정이 잠겼습니다. %1분 뒤에 다시 시도하세요.").replace("%1", left[1])
                           : Tr.t("암호를 여러 번 틀려서 계정이 잠겼습니다. 조금 뒤에 다시 시도하세요.")
            return lockMsg
        }
        return m
    }
    function show() {
        if (!uiVisible) uiVisible = true
        now = new Date()        // after a suspend the minute timer may be behind
        hideTimer.restart()
        if (!noPassword) pw.forceActiveFocus()
    }
    function submit() {
        if (noPassword) { Qt.quit(); return }
        if (busy) return
        var p = pw.text
        failed = false
        info = lockMsg
        retryPw = lockMsg !== "" ? p : ""
        busy = true
        // not with a focused text input: QTBUG-55460 when the greeter quits
        root.forceActiveFocus()
        // PAM must be waiting for the password: right after the screen wakes its conversation takes up to
        // ~3 s to ask (measured 2.6 s), and an answer sent before that was dropped, leaving "확인하는 중…" for
        // good. Then it is kept and sent when PAM asks.
        if (waiting && !authenticator.pamTimeout) { waiting = false; authenticator.respond(p) }
        else { pendingPassword = p; authenticator.startAuthenticating() }
    }
    property bool waiting: false           // PAM has asked for the password and not had it yet

    onClearPassword: { pw.text = ""; pendingPassword = "" }
    onUiVisibleChanged: {
        if (uiVisible) {
            if (Window.window) Window.window.requestActivate()
            authenticator.startAuthenticating()
        } else {
            pw.text = ""
            failed = false
            // the hidden password field must not keep the key focus: the next key has to reach Keys.onPressed
            // below, which shows the login part again (after the 30 s idle hide the keyboard woke nothing)
            root.forceActiveFocus()
        }
    }
    onNotificationChanged: if (notification) info = ko(notification)

    Connections {
        target: authenticator
        function onFailed(kind) {
            if (kind !== 0) return            // fingerprint etc.: its own message arrives as info/error
            root.waiting = false
            if (root.retryPw !== "") {         // see retryPw: once more in a new conversation
                root.pendingRetry = root.retryPw
                root.retryPw = ""
                root.lockMsg = ""
                authenticator.startAuthenticating()
                retryFallback.restart()
                return                         // still "확인하는 중…": no shake, no message yet
            }
            root.busy = false
            root.failed = true
            root.info = ""
            root.lockMsg = ""               // the next round says it again when the account is still locked
            pw.text = ""
            shake.restart()
            authenticator.startAuthenticating()
            root.show()
        }
        function onSucceeded() {
            authenticator.stopAuthenticating()
            root.busy = false
            if (authenticator.hadPrompt) { Qt.quit(); return }
            // nothing was asked (account without a password): unlock with one button
            root.noPassword = true
            root.uiVisible = true
            unlockBtn.forceActiveFocus()
        }
        function onInfoMessageChanged() { var m = root.ko(authenticator.infoMessage); if (m) { root.info = m; root.uiVisible = true } }
        function onErrorMessageChanged() { var m = root.ko(authenticator.errorMessage); if (m) { root.info = m; root.uiVisible = true } }
        function onPromptChanged() { var m = root.ko(authenticator.prompt); if (m) root.info = m }
        function onPromptForSecretChanged() {
            root.waiting = authenticator.promptForSecret !== ""
            if (!root.waiting) return
            if (root.pendingRetry !== "") { root.sendRetry(); return }
            if (root.pendingPassword !== "") { root.waiting = false; retrySend.p = root.pendingPassword; root.pendingPassword = ""; retrySend.restart(); return }
            root.busy = false; if (root.uiVisible && !root.noPassword) pw.forceActiveFocus()
        }
    }
    function sendRetry() {
        retryFallback.stop()
        var p = pendingRetry
        pendingRetry = ""
        if (lockMsg !== "") {                  // the new conversation says: still locked. Not sent (a wrong
            busy = false                       // password would count again); the lock message is shown
            pw.text = ""
            show()
            return
        }
        // not from inside the prompt signal: the greeter registers the prompt as pending only after it has
        // told us (an answer given synchronously was dropped: "Received prompt response, but no pending
        // prompt was found!", and the attempt then hung on "확인하는 중…")
        waiting = false
        retrySend.p = p
        retrySend.restart()
    }
    Timer { id: retrySend; property string p: ""; interval: 40; onTriggered: { var x = p; p = ""; authenticator.respond(x) } }
    // The prompt of the new conversation normally comes within milliseconds, but up to ~3 s after a wake (see
    // submit()). The password is only ever sent from the prompt signal: sent blind after 1.5 s (as before) it
    // was dropped when PAM had not asked yet, and the password had to be typed again. This timer only ends
    // the wait when no prompt comes at all, so "확인하는 중…" cannot stay for good.
    Timer {
        id: retryFallback; interval: 10000
        onTriggered: {
            if (root.pendingRetry === "") return
            root.pendingRetry = ""
            root.busy = false
            pw.text = ""
            root.info = Tr.t("확인하지 못했습니다. 암호를 다시 입력하세요.")
            root.show()
        }
    }

    Sessions.SessionManagement { id: session; onAboutToSuspend: root.clearPassword() }

    // keeps the PAM conversation alive while the login part is shown (as Plasma's lock screen does)
    Timer {
        interval: 1000; repeat: true; running: root.uiVisible && !authenticator.unlocked
        onTriggered: {
            authenticator.startAuthenticating()
            // a password typed while PAM was restarting after a timeout
            if (root.pendingPassword.length > 0 && root.waiting && !authenticator.pamTimeout) { root.waiting = false; authenticator.respond(root.pendingPassword); root.pendingPassword = "" }
        }
    }
    // back to the clock after 30 idle seconds with an empty field
    Timer { id: hideTimer; interval: 30000; onTriggered: { if (pw.text.length === 0 && !root.busy && !root.noPassword) root.uiVisible = false; else restart() } }
    Timer { id: infoTimer; interval: 5000; onTriggered: root.info = "" }
    onInfoChanged: if (info) infoTimer.restart()

    // ---- background: the SDDM picture (Tide night, blurred beforehand: no shader needed) ----
    Rectangle { anchors.fill: parent; color: "#1C1C1F" }
    // 주의(성능): 이걸 바꾸면 느려져요 — 배경은 미리 흐리게 만들어 둔 그림이에요. 실시간 블러(셰이더)를 쓰면 프레임마다 비용이 들어요
    Image {
        anchors.fill: parent
        source: "file:///usr/share/sddm/themes/delayos/background.jpg"
        fillMode: Image.PreserveAspectCrop
        asynchronous: false
    }
    Rectangle { anchors.fill: parent; color: "black"; opacity: root.uiVisible ? 0.30 : 0.18; Behavior on opacity { NumberAnimation { duration: root.ms(220) } } }

    // fade in when the screen gets locked
    opacity: 0
    NumberAnimation on opacity { from: 0; to: 1; duration: root.ms(220); easing.type: Easing.OutCubic }

    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: root.uiVisible ? Qt.ArrowCursor : Qt.BlankCursor
        property bool seen: false
        onPositionChanged: { if (seen) root.show(); seen = true }
        onPressed: root.show()
    }
    focus: true
    Keys.onEscapePressed: { if (uiVisible && !noPassword) { uiVisible = false; root.clearPassword() } }   // kscreenlocker turns the screen off
    Keys.onPressed: function(event) {
        if (noPassword) { if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) Qt.quit(); return }
        root.show()
        // the key that woke the screen already belongs to the password
        if (event.text && event.text.length === 1 && event.text.charCodeAt(0) >= 32 && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
            pw.insert(pw.cursorPosition, event.text)
            event.accepted = true
        }
    }

    // ---- clock ----
    property date now: new Date()
    // HH:mm only: wake at the next minute instead of every second (fewer wake-ups while the screen is locked)
    // 주의(성능): 이걸 바꾸면 느려져요 — 시계는 다음 분이 될 때만 깨어나요. 1초마다 돌리면 잠긴 화면에서 CPU 가 계속 깨어나요
    Timer {
        running: true; repeat: true
        interval: 60000 - (root.now.getSeconds() * 1000 + root.now.getMilliseconds()) + 20
        onTriggered: root.now = new Date()
    }
    // Wake: the clock moves up and shrinks to 75 % (96 -> 72 px) and the login part rises in. Only scale,
    // translation and opacity move (the font size used to be animated: the text was laid out and its glyphs
    // drawn again in every frame of it). 200-220 ms, ease-out, scaled by KDE's speed (instant at 0).
    Column {
        id: clock
        anchors.horizontalCenter: parent.horizontalCenter
        y: root.height * 0.30
        spacing: 4
        transformOrigin: Item.Top
        scale: root.uiVisible ? 0.75 : 1
        Behavior on scale { NumberAnimation { duration: root.ms(220); easing.type: Easing.BezierSpline; easing.bezierCurve: [0.2, 0.8, 0.2, 1, 1, 1] } }
        transform: Translate {
            y: root.uiVisible ? -root.height * 0.14 : 0
            Behavior on y { NumberAnimation { duration: root.ms(220); easing.type: Easing.BezierSpline; easing.bezierCurve: [0.2, 0.8, 0.2, 1, 1, 1] } }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: Qt.formatTime(root.now, "HH:mm")
            color: "#F7F7F8"
            font.family: root.fontFamily; font.pixelSize: 96; font.weight: Font.Light
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: Tr.ko ? Qt.locale("ko_KR").toString(root.now, "M월 d일 dddd") : Qt.locale("en_US").toString(root.now, "dddd, MMMM d")
            color: "#F7F7F8"
            opacity: 0.85
            font.family: root.fontFamily; font.pixelSize: 21; font.weight: Font.Medium
        }
    }
    Text {   // hint while only the clock shows
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 48
        text: Tr.t("잠금을 해제하려면 아무 키나 누르세요")
        color: "#F7F7F8"
        opacity: root.uiVisible ? 0 : 0.6
        Behavior on opacity { NumberAnimation { duration: root.ms(200) } }
        font.family: root.fontFamily; font.pixelSize: 13
    }

    // ---- user + password ----
    Connections {
        target: root
        function onUiVisibleChanged() {
            loginIn.stop(); loginOut.stop()
            if (root.motion <= 0) { login.opacity = root.uiVisible ? 1 : 0; login.scale = 1; loginShift.y = 0; return }
            if (root.uiVisible) { login.opacity = Math.max(login.opacity, 0.35); loginIn.start() }
            else loginOut.start()
        }
    }
    ParallelAnimation {
        id: loginIn
        NumberAnimation { target: login; property: "opacity"; to: 1; duration: root.ms(200); easing.type: Easing.OutCubic }
        NumberAnimation { target: login; property: "scale"; to: 1; duration: root.ms(220); easing.type: Easing.BezierSpline; easing.bezierCurve: [0.2, 0.8, 0.2, 1, 1, 1] }
        NumberAnimation { target: loginShift; property: "y"; to: 0; duration: root.ms(220); easing.type: Easing.BezierSpline; easing.bezierCurve: [0.2, 0.8, 0.2, 1, 1, 1] }
    }
    SequentialAnimation {
        id: loginOut
        NumberAnimation { target: login; property: "opacity"; to: 0; duration: root.ms(180); easing.type: Easing.OutCubic }
        ScriptAction { script: { login.scale = 0.97; loginShift.y = 10 } }
    }
    Column {
        id: login
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: 70
        spacing: 0
        // wakes from 35 % (there in the first frame: the key that woke it is already in the field), 97 % and
        // 10 px lower; goes back to the clock with a plain fade
        opacity: 0
        scale: 0.97
        visible: opacity > 0
        transform: Translate { id: loginShift; y: 10 }

        Rectangle {
            id: avatar
            anchors.horizontalCenter: parent.horizontalCenter
            width: 88; height: 88; radius: 44
            color: "#37373C"
            border.width: 1
            border.color: Qt.rgba(1, 1, 1, 0.12)
            Text {
                anchors.centerIn: parent
                visible: face.status !== Image.Ready
                text: (root.userName || "?").charAt(0).toUpperCase()
                color: "#F7F7F8"
                font.family: root.fontFamily; font.pixelSize: 36; font.weight: Font.DemiBold
            }
            Image {   // the user's picture (~/.face.icon), cut to a circle
                id: face
                anchors.fill: parent
                anchors.margins: 1
                source: root.userImage
                sourceSize: Qt.size(176, 176)
                fillMode: Image.PreserveAspectCrop
                visible: false
                layer.enabled: true
            }
            Rectangle { id: faceMask; anchors.fill: face; radius: width / 2; visible: false; layer.enabled: true }
            MultiEffect {
                anchors.fill: face
                source: face
                maskEnabled: true
                maskSource: faceMask
                visible: face.status === Image.Ready
            }
        }
        Item { width: 1; height: 14 }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: root.userName
            color: "#F7F7F8"
            font.family: root.fontFamily; font.pixelSize: 20; font.weight: Font.DemiBold
        }
        Item { width: 1; height: 18 }

        Rectangle {
            id: field
            visible: !root.noPassword
            anchors.horizontalCenter: parent.horizontalCenter
            width: 280; height: 40; radius: 10
            color: "#2D2D31"
            border.width: pw.activeFocus ? 1.5 : 1
            border.color: root.failed ? "#E5484D" : (pw.activeFocus ? root.accent : Qt.rgba(1, 1, 1, 0.08))
            opacity: root.busy ? 0.7 : 1
            transform: Translate { id: shakeT; x: 0 }
            SequentialAnimation {
                id: shake
                NumberAnimation { target: shakeT; property: "x"; to: -8; duration: root.ms(50) }
                NumberAnimation { target: shakeT; property: "x"; to: 8; duration: root.ms(70) }
                NumberAnimation { target: shakeT; property: "x"; to: -5; duration: root.ms(60) }
                NumberAnimation { target: shakeT; property: "x"; to: 0; duration: root.ms(50) }
            }
            TextInput {
                id: pw
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 44
                verticalAlignment: TextInput.AlignVCenter
                echoMode: TextInput.Password
                passwordCharacter: "●"
                color: "#F7F7F8"
                selectionColor: Qt.rgba(0.30, 0.42, 1.0, 0.35)
                font.family: root.fontFamily; font.pixelSize: 14
                clip: true
                readOnly: root.busy
                activeFocusOnTab: true
                inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                onTextChanged: { if (text.length) { root.failed = false; hideTimer.restart() } }
                Keys.onReturnPressed: root.submit()
                Keys.onEnterPressed: root.submit()
                Keys.onEscapePressed: { root.uiVisible = false; root.clearPassword(); root.forceActiveFocus() }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: pw.text.length === 0
                    text: root.busy ? Tr.t("확인하는 중…") : Tr.t("암호")
                    color: "#8E8E95"
                    font.family: root.fontFamily; font.pixelSize: 14
                }
            }
            Rectangle {   // submit arrow
                anchors.right: parent.right
                anchors.rightMargin: 5
                anchors.verticalCenter: parent.verticalCenter
                width: 30; height: 30; radius: 10
                color: sm.containsMouse ? Qt.rgba(1, 1, 1, 0.10) : "transparent"
                Image { anchors.centerIn: parent; width: 16; height: 16; sourceSize: Qt.size(32, 32); source: root.iconDir + "delayos-sym-arrow-right.svg" }
                MouseArea { id: sm; anchors.fill: parent; hoverEnabled: true; onClicked: root.submit() }
            }
        }
        Rectangle {   // account without a password
            id: unlockBtn
            visible: root.noPassword
            anchors.horizontalCenter: parent.horizontalCenter
            width: 280; height: 40; radius: 10
            color: um.containsMouse || activeFocus ? Qt.lighter(root.accent, 1.08) : root.accent
            Text { anchors.centerIn: parent; text: Tr.t("잠금 해제"); color: "white"; font.family: root.fontFamily; font.pixelSize: 14; font.weight: Font.DemiBold }
            MouseArea { id: um; anchors.fill: parent; hoverEnabled: true; onClicked: Qt.quit() }
            Keys.onReturnPressed: Qt.quit()
            Keys.onEnterPressed: Qt.quit()
        }
        Item { width: 1; height: 12 }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(root.width - 48, 520)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: root.lockMsg !== "" ? root.lockMsg
                : root.failed ? Tr.t("암호가 올바르지 않습니다. 다시 시도하세요.") : (root.info ? root.info : " ")
            color: root.failed || root.lockMsg !== "" ? "#FF8A8F" : "#C2C2C8"
            font.family: root.fontFamily; font.pixelSize: 12
        }
    }

    // ---- bottom right: sleep, switch user ----
    Row {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 28
        spacing: 8
        opacity: root.uiVisible ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: root.ms(200) } }
        Repeater {
            model: [
                { icon: "delayos-sym-moon.svg", label: Tr.t("절전 모드"), ok: session.canSuspend, act: 0 },
                { icon: "delayos-sym-user.svg", label: Tr.t("사용자 전환"), ok: session.canSwitchUser, act: 1 }
            ]
            Rectangle {
                id: lbtn
                visible: modelData.ok
                width: 40; height: 40; radius: 20
                color: pm.containsMouse || activeFocus ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(1, 1, 1, 0.08)
                function act() { modelData.act === 0 ? session.suspend() : session.switchUser() }
                // keyboard: Tab from the password field; Space / Enter press, ← → the neighbour; accent ring
                activeFocusOnTab: root.uiVisible
                Keys.onPressed: function(e) {
                    if (e.key === Qt.Key_Space || e.key === Qt.Key_Return || e.key === Qt.Key_Enter) lbtn.act()
                    else if (e.key === Qt.Key_Left || e.key === Qt.Key_Right) { var n = lbtn.nextItemInFocusChain(e.key === Qt.Key_Right); if (n) n.forceActiveFocus() }
                    else return
                    e.accepted = true
                }
                Rectangle { visible: lbtn.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: 23; color: "transparent"; border.width: 2; border.color: root.accent }
                Image { anchors.centerIn: parent; width: 18; height: 18; sourceSize: Qt.size(36, 36); source: root.iconDir + modelData.icon }
                MouseArea {
                    id: pm
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: lbtn.act()
                }
                Rectangle {   // tooltip
                    visible: pm.containsMouse || lbtn.activeFocus
                    anchors.bottom: parent.top
                    anchors.bottomMargin: 8
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: tipT.implicitWidth + 16; height: 26; radius: 10
                    color: Qt.rgba(0.03, 0.06, 0.10, 0.85)
                    Text { id: tipT; anchors.centerIn: parent; text: modelData.label; color: "#F7F7F8"; font.family: root.fontFamily; font.pixelSize: 12 }
                }
            }
        }
    }

    Component.onCompleted: root.forceActiveFocus()
}
