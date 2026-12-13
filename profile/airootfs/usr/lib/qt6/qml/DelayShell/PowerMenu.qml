// 하는 일: 전원 메뉴예요 (잠금, 로그아웃, 절전, 다시 시작, 시스템 종료).
// 부르는 곳: StartPanel.qml(시작 메뉴 전원 단추), ControlCenter.qml(전원 단추), plasmoids/org.delayos.winx/contents/ui/main.qml.
import QtQuick
import org.kde.plasma.private.sessions as Sessions
import DelayUI
import "MenuNav.js" as MenuNav

// Power menu (design decision §4.2 footer / §6.1 Power): 잠금, 로그아웃, 절전, 다시 시작, 시스템 종료.
// Open with openAt(x, y): (x, y) is the bottom-right (anchorBottom) or top-right corner in screen px.
PopupWindow {
    id: menu
    panelWidth: 200
    // fixed: a Column in a hidden window is not laid out yet
    panelHeight: 12 + 9 + 32 * ((sm.canLock ? 1 : 0) + (sm.canLogout ? 1 : 0) + (sm.canSuspend ? 1 : 0) + (sm.canReboot ? 1 : 0) + (sm.canShutdown ? 1 : 0))
    radius: Theme.rMd
    signal actionTaken()
    // true when it was closed with Esc: only then does the popup that opened it take the focus back (closed by
    // a click on another window, re-activating the parent stole the focus from that window)
    property bool returnFocus: false
    // called from the onClosed of the popup that opened it (owner): Esc gives it the focus back; a click inside
    // the owner leaves it open (it is active again by then); a click on anything else closes it as well
    function giveBack(owner) {
        if (!owner.shown)
            return
        if (returnFocus) {
            owner.requestActivate()
            return
        }
        _owner = owner
        ownerCheck.restart()
    }
    property var _owner: null
    property Timer ownerCheck: Timer {
        interval: 150
        onTriggered: if (menu._owner && menu._owner.shown && !menu._owner.active) menu._owner.close()
    }

    onAboutToShow: { MenuNav.reset(col); keyHl.sync() }
    function openAt(rightX, edgeY, above) {
        returnFocus = false
        posX = Math.round(rightX - panelWidth)
        posY = Math.round(above ? edgeY - panelHeight : edgeY)
        open()
    }

    Sessions.SessionManagement { id: sm }

    function run(what) {
        close()
        actionTaken()
        Qt.callLater(function() {
            // 0 = SessionManagement.ConfirmationMode.Skip: like Windows' Start menu, the choice in this menu is
            // the confirmation; without it Plasma showed its logout screen ("지금 다시 시작 / 취소") as well
            if (what === "lock") sm.lock()
            else if (what === "logout") sm.requestLogout(0)
            else if (what === "sleep") sm.suspend()
            else if (what === "reboot") sm.requestReboot(0)
            else if (what === "shutdown") sm.requestShutdown(0)
        })
    }

    FocusScope {
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: { menu.returnFocus = true; menu.close() }
        Keys.onDownPressed: { MenuNav.move(col, 1); keyHl.sync() }
        Keys.onUpPressed: { MenuNav.move(col, -1); keyHl.sync() }
        Keys.onReturnPressed: MenuNav.trigger(col)
        Keys.onEnterPressed: MenuNav.trigger(col)
        Keys.onSpacePressed: MenuNav.trigger(col)
        MenuKeyHighlight { id: keyHl; col: col }
        Column {
            id: col
            y: 6
            width: parent.width
            MenuItem { text: Tr.t("잠금"); glyph: "lock"; visible: sm.canLock; onTriggered: menu.run("lock") }
            MenuItem { text: Tr.t("로그아웃"); glyph: "log-out"; visible: sm.canLogout; onTriggered: menu.run("logout") }
            MenuItem { separator: true; visible: (sm.canLock || sm.canLogout) && (sm.canSuspend || sm.canReboot || sm.canShutdown) }
            MenuItem { text: Tr.t("절전 모드"); glyph: "moon"; visible: sm.canSuspend; onTriggered: menu.run("sleep") }
            MenuItem { text: Tr.t("다시 시작"); glyph: "rotate-cw"; visible: sm.canReboot; onTriggered: menu.run("reboot") }
            MenuItem { text: Tr.t("시스템 종료"); glyph: "power"; visible: sm.canShutdown; onTriggered: menu.run("shutdown") }
        }
    }
}
