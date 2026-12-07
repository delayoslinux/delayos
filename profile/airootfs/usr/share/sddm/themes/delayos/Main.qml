// 하는 일: 로그인 화면(SDDM)이에요 (시계, 사용자, 암호 칸, 세션 고르기, 전원 단추).
// 부르는 곳: SDDM 이 불러요 (etc/sddm.conf.d/10-delay.conf 의 테마 설정).
// DelayOS SDDM greeter (ui-spec §1): wallpaper blurred 40 px + 30 % black, clock 72 px Light,
// date 16 px, 88 px avatar (initial on card-2), name 20 px Semibold, 280×40 password field.
import QtQuick
import "file:///usr/lib/qt6/qml/DelayUI/Tr.js" as Tr

Rectangle {
    id: root
    width: 1920
    height: 1080
    color: "#1C1C1F"

    readonly property color accent: config.accent ? config.accent : "#4D6BFE"
    readonly property string fontFamily: config.font ? config.font : "Inter"
    readonly property real dim: config.dim ? Number(config.dim) : 0.30
    property int userIndex: userModel.lastIndex >= 0 ? userModel.lastIndex : 0
    property var users: []
    property int sessionIndex: sessionModel.lastIndex >= 0 ? sessionModel.lastIndex : 0
    property bool failed: false

    // collect user data (name, realName) from the model
    Repeater {
        model: userModel
        delegate: Item {
            Component.onCompleted: {
                var u = root.users.slice()
                u[index] = { name: model.name, real: model.realName || model.name, icon: model.icon || "" }
                root.users = u
            }
        }
    }
    readonly property var cur: users.length > userIndex ? users[userIndex] : ({ name: userModel.lastUser || "", real: userModel.lastUser || "", icon: "" })

    // Five wrong passwords lock the account for five minutes (pam_faillock; DelayOS sets deny = 5 and
    // unlock_time = 300 in /etc/security/faillock.conf, the Arch default was 3 and 10 minutes). PAM says so
    // in an information message; the greeter only showed "암호가 올바르지 않습니다", also for the right password,
    // so a person who mistyped a few times kept typing a correct password that was refused.
    // (Every login here is a new PAM conversation, so the lock screen's "first password after the lockout"
    // problem does not exist on this screen.)
    property string pamInfo: ""             // PAM's messages of this attempt
    property string lockMsg: ""
    function lockText(all) {
        if (!/locked|잠겼|잠금|잠김|too many/i.test(all)) return ""
        var m = all.match(/(\d+)\s*(?:minutes?|분)/i)
        return m ? Tr.t("암호를 여러 번 틀려서 계정이 잠겼습니다. %1분 뒤에 다시 시도하세요.").replace("%1", m[1])
                 : Tr.t("암호를 여러 번 틀려서 계정이 잠겼습니다. 잠시 뒤에 다시 시도하세요.")
    }
    Connections {
        target: sddm
        function onInformationMessage(message) { root.pamInfo += "\n" + message }
        function onLoginFailed() {
            root.loggingIn = false
            loginGuard.stop()
            pw.text = ""
            root.lockMsg = root.lockText(root.pamInfo)
            root.failed = true
            shake.restart()
            pw.forceActiveFocus()
        }
        function onLoginSucceeded() { root.failed = false; root.lockMsg = ""; loginGuard.stop() }
    }
    // an answer that never comes (a PAM module that hangs) must not leave Enter dead for good
    Timer { id: loginGuard; interval: 20000; onTriggered: root.loggingIn = false }

    // ---- background ----------------------------------------------------------------
    // background.jpg is the Orbit night wallpaper (works with the
    // software renderer too, no shader effect needed).
    Image {
        id: wall
        anchors.fill: parent
        source: config.background ? config.background : "background.jpg"
        fillMode: Image.PreserveAspectCrop
        asynchronous: false
    }
    Rectangle { anchors.fill: parent; color: "black"; opacity: root.dim }

    // ---- clock ---------------------------------------------------------------------
    property date now: new Date()
    Timer { interval: 1000; running: true; repeat: true; onTriggered: root.now = new Date() }

    Column {
        id: clock
        anchors.horizontalCenter: parent.horizontalCenter
        y: root.height * 0.16
        spacing: 4
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: Qt.formatTime(root.now, "HH:mm")
            color: "#F7F7F8"
            font.family: root.fontFamily; font.pixelSize: 72; font.weight: Font.Light
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: Tr.ko ? Qt.locale("ko_KR").toString(root.now, "M월 d일 dddd") : Qt.locale("en_US").toString(root.now, "dddd, MMMM d")
            color: "#F7F7F8"
            opacity: 0.85
            font.family: root.fontFamily; font.pixelSize: 16; font.weight: Font.Medium
        }
    }

    // ---- user + password -------------------------------------------------------------
    Column {
        id: login
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: 70
        spacing: 0

        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 24
            Item {   // previous user
                width: 28; height: 88
                visible: root.users.length > 1
                activeFocusOnTab: true
                Keys.onPressed: (e) => { if (e.key === Qt.Key_Space || e.key === Qt.Key_Return || e.key === Qt.Key_Enter) { root.userIndex = (root.userIndex + root.users.length - 1) % root.users.length; e.accepted = true } }
                Rectangle { visible: parent.activeFocus; anchors.centerIn: parent; width: 34; height: 34; radius: 17; color: "transparent"; border.width: 2; border.color: root.accent }
                Image { anchors.centerIn: parent; width: 20; height: 20; sourceSize: Qt.size(40, 40); source: "file:///usr/share/icons/DelayOS/symbolic/actions/delayos-sym-chevron-left.svg"; opacity: lm.containsMouse ? 1 : 0.6 }
                MouseArea { id: lm; anchors.fill: parent; hoverEnabled: true; onClicked: { root.userIndex = (root.userIndex + root.users.length - 1) % root.users.length; pw.forceActiveFocus() } }
            }
            Rectangle {
                id: avatar
                width: 88; height: 88; radius: 44
                color: "#37373C"
                border.width: 1
                border.color: Qt.rgba(1, 1, 1, 0.12)
                Text {
                    anchors.centerIn: parent
                    text: (root.cur.real || "?").charAt(0).toUpperCase()
                    color: "#F7F7F8"
                    font.family: root.fontFamily; font.pixelSize: 36; font.weight: Font.DemiBold
                }
            }
            Item {   // next user
                width: 28; height: 88
                visible: root.users.length > 1
                activeFocusOnTab: true
                Keys.onPressed: (e) => { if (e.key === Qt.Key_Space || e.key === Qt.Key_Return || e.key === Qt.Key_Enter) { root.userIndex = (root.userIndex + 1) % root.users.length; e.accepted = true } }
                Rectangle { visible: parent.activeFocus; anchors.centerIn: parent; width: 34; height: 34; radius: 17; color: "transparent"; border.width: 2; border.color: root.accent }
                Image { anchors.centerIn: parent; width: 20; height: 20; sourceSize: Qt.size(40, 40); source: "file:///usr/share/icons/DelayOS/symbolic/actions/delayos-sym-chevron-right.svg"; opacity: rm.containsMouse ? 1 : 0.6 }
                MouseArea { id: rm; anchors.fill: parent; hoverEnabled: true; onClicked: { root.userIndex = (root.userIndex + 1) % root.users.length; pw.forceActiveFocus() } }
            }
        }
        Item { width: 1; height: 14 }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: root.cur.real
            color: "#F7F7F8"
            font.family: root.fontFamily; font.pixelSize: 20; font.weight: Font.DemiBold
        }
        Item { width: 1; height: 18 }

        Rectangle {
            id: field
            anchors.horizontalCenter: parent.horizontalCenter
            width: 280; height: 40; radius: 10
            color: "#2D2D31"
            border.width: pw.activeFocus ? 1.5 : 1
            border.color: root.failed ? "#E5484D" : (pw.activeFocus ? root.accent : Qt.rgba(1, 1, 1, 0.08))
            transform: Translate { id: shakeT; x: 0 }
            SequentialAnimation {
                id: shake
                NumberAnimation { target: shakeT; property: "x"; to: -8; duration: 50 }
                NumberAnimation { target: shakeT; property: "x"; to: 8; duration: 70 }
                NumberAnimation { target: shakeT; property: "x"; to: -5; duration: 60 }
                NumberAnimation { target: shakeT; property: "x"; to: 0; duration: 50 }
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
                selectionColor: Qt.rgba(0.96, 0.49, 0.40, 0.35)
                font.family: root.fontFamily; font.pixelSize: 14
                clip: true
                focus: true
                activeFocusOnTab: true
                onTextChanged: root.failed = false
                Keys.onReturnPressed: root.doLogin()
                Keys.onEnterPressed: root.doLogin()
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: pw.text.length === 0
                    text: Tr.t("암호")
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
                Image { anchors.centerIn: parent; width: 16; height: 16; sourceSize: Qt.size(32, 32); source: "file:///usr/share/icons/DelayOS/symbolic/actions/delayos-sym-arrow-right.svg" }
                MouseArea { id: sm; anchors.fill: parent; hoverEnabled: true; onClicked: root.doLogin() }
            }
        }
        Item { width: 1; height: 12 }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: root.lockMsg !== "" ? root.lockMsg
                : root.failed ? Tr.t("암호가 올바르지 않습니다. 다시 시도하세요.") : (keyboard.capsLock ? Tr.t("Caps Lock이 켜져 있습니다") : " ")
            color: root.failed || root.lockMsg !== "" ? "#FF8A8F" : "#C2C2C8"
            font.family: root.fontFamily; font.pixelSize: 12
        }
    }

    // one attempt at a time: a double Enter sent two logins (the second failed and shook the field over the session start)
    property bool loggingIn: false
    function doLogin() {
        if (loggingIn) return
        loggingIn = true
        pamInfo = ""
        loginGuard.restart()
        sddm.login(root.cur.name, pw.text, root.sessionIndex)
    }

    // ---- power (bottom-right) ----------------------------------------------------------
    Row {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 28
        spacing: 8
        Repeater {
            model: [
                { icon: "delayos-sym-moon.svg", label: Tr.t("절전 모드"), ok: sddm.canSuspend, act: 0 },
                { icon: "delayos-sym-restart.svg", label: Tr.t("다시 시작"), ok: sddm.canReboot, act: 1 },
                { icon: "delayos-sym-power.svg", label: Tr.t("시스템 종료"), ok: sddm.canPowerOff, act: 2 }
            ]
            Rectangle {
                id: pbtn
                visible: modelData.ok
                width: 40; height: 40; radius: 20
                color: pm.containsMouse || activeFocus ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(1, 1, 1, 0.08)
                function act() { modelData.act === 0 ? sddm.suspend() : (modelData.act === 1 ? sddm.reboot() : sddm.powerOff()) }
                // keyboard: Tab from the password field reaches them (ring in the accent colour, the label shows);
                // Space / Enter press, ← → go to the neighbour
                activeFocusOnTab: true
                Keys.onPressed: (e) => {
                    if (e.key === Qt.Key_Space || e.key === Qt.Key_Return || e.key === Qt.Key_Enter) pbtn.act()
                    else if (e.key === Qt.Key_Left || e.key === Qt.Key_Right) { var n = pbtn.nextItemInFocusChain(e.key === Qt.Key_Right); if (n) n.forceActiveFocus() }
                    else return
                    e.accepted = true
                }
                Rectangle { visible: pbtn.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: 23; color: "transparent"; border.width: 2; border.color: root.accent }
                Image { anchors.centerIn: parent; width: 18; height: 18; sourceSize: Qt.size(36, 36); source: "file:///usr/share/icons/DelayOS/symbolic/actions/" + modelData.icon }
                MouseArea {
                    id: pm
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: pbtn.act()
                }
                Rectangle {   // tooltip
                    visible: pm.containsMouse || pbtn.activeFocus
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

    // Fade in from the boot splash colour (#0C0C0E) instead of popping up out of a black screen
    Rectangle {
        anchors.fill: parent
        z: 1000
        color: "#0C0C0E"
        opacity: 1
        visible: opacity > 0
        NumberAnimation on opacity { from: 1; to: 0; duration: 420; easing.type: Easing.OutCubic }
    }

    Component.onCompleted: pw.forceActiveFocus()
}
