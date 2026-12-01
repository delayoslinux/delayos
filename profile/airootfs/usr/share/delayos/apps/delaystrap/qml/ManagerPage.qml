import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// 관리자: the clients DelayStrap manages. Only Roblox Player in Sober: Sober has no Studio (VinegarHQ points to
// Vinegar), and old "classic" clients / regional builds are not offered (docs/delaystrap.md).
Page {
    id: pg
    icon: "g:hdd"
    title: "관리자"
    subtitle: "Roblox 클라이언트를 설치하고 업데이트하고 복구합니다."
    property var disk: null
    function mb(n) { return n >= 1073741824 ? (n / 1073741824).toFixed(1) + " GB" : Math.round(n / 1048576) + " MB" }
    Component.onCompleted: app.call("dsback.storage", [], function(r) { pg.disk = r })
    // a job starting or ending (progress <-> buttons, 설치됨 <-> 설치되지 않음) cross-fades the card in place (swapMs)
    readonly property string jobNow: app.job
    readonly property bool installed: !!app.st.installed
    onJobNowChanged: stateIn.play()
    onInstalledChanged: stateIn.play()
    SAppear { id: stateIn; target: clientCol }

    RowLayout {
        Layout.fillWidth: true; spacing: 12
        Rectangle {
            Layout.fillWidth: true; Layout.preferredHeight: 200; radius: Theme.rMd; color: Theme.card
            border.width: 1.5; border.color: Theme.accent
            ColumnLayout {
                id: clientCol
                x: 18; y: 18; width: parent.width - 36; spacing: 8
                RowLayout { spacing: 12
                    SAppIcon { source: "delayos-delaystrap"; size: 44 }
                    ColumnLayout { spacing: 2
                        SText { text: "Roblox Player (Sober)"; font.pixelSize: 16; font.weight: Font.DemiBold }
                        SText { role: "sub"; text: app.st.installed ? "설치됨 · Sober " + (app.st.version || "?") + (app.st.system ? " · 시스템 설치" : " · 사용자 설치") : "설치되지 않음" } } }
                SProgress { visible: app.job !== ""; Layout.fillWidth: true; value: Math.max(0, app.frac); indeterminate: app.frac < 0 }
                SText { visible: app.job !== ""; text: app.line; role: "sub"; Layout.fillWidth: true; elide: Text.ElideRight }
                SText { visible: app.job === "" && app.updateState !== ""; role: "sub"
                        text: app.updateState === "checking" ? "업데이트 확인 중…" : app.updateState === "available" ? "업데이트가 있습니다" : "최신 버전입니다" }
                Item { Layout.fillHeight: true }
                Flow { Layout.fillWidth: true; spacing: 8
                    SButton { visible: !app.st.installed; kind: "accent"; text: "설치"; icon: "g:package"; enabled: app.job === ""; onClicked: app.installAsk++ }
                    SButton { visible: app.st.installed; kind: app.updateState === "available" ? "accent" : "ghost"; text: app.updateState === "available" ? "업데이트" : "업데이트 확인"
                              enabled: app.job === ""; busy: app.updateState === "checking"; onClicked: app.updateState === "available" ? app.updateSober() : app.checkUpdate() }
                    SButton { visible: app.st.installed; text: "복구"; enabled: app.job === ""; onClicked: repairDlg.open() }
                    SButton { visible: app.st.installed; kind: "danger"; text: "제거"; enabled: app.job === ""; onClicked: removeDlg.open() } }
            }
        }
        Rectangle {
            Layout.preferredWidth: 260; Layout.preferredHeight: 200; radius: Theme.rMd; color: Theme.card
            ColumnLayout {
                x: 16; y: 16; width: parent.width - 32; spacing: 6
                SText { text: "저장 공간"; font.weight: Font.DemiBold }
                Repeater {
                    model: [["Roblox 앱과 로그인", "data"], ["캐시", "cache"], ["설정", "config"], ["모드", "overlay"]]
                    RowLayout { Layout.fillWidth: true
                        SText { text: modelData[0]; role: "sub"; Layout.fillWidth: true }
                        SText { text: pg.disk ? pg.mb(pg.disk[modelData[1]]) : "…"; role: "sub" } }
                }
                Item { Layout.fillHeight: true }
                SButton { text: "폴더 열기"; onClicked: sys.openUrl("file://" + (pg.disk ? pg.disk.var : "")) }
            }
        }
    }
    SText { role: "sub"; Layout.fillWidth: true; Layout.topMargin: 8; wrapMode: Text.Wrap
        text: "Sober는 Flathub에서 업데이트되고, Roblox 앱(APK)은 Sober가 필요한 버전을 직접 내려받습니다. 배포 채널 선택은 Sober가 지원하지 않습니다." }

    SDialog {
        id: repairDlg; parent: app.contentItem; title: "Sober 복구"; acceptText: "다시 설치"
        SText { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "Flathub에서 Sober를 다시 설치합니다. 설정과 로그인 정보, 내려받은 Roblox는 그대로 둡니다." }
        onAccepted: { close(); app.repairSober() }
    }
    SDialog {
        id: removeDlg; parent: app.contentItem; title: "Sober 제거"; acceptText: "제거"; acceptKind: "danger"
        SText { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "Sober 프로그램을 제거합니다. 로그인 정보와 설정(~/.var/app/org.vinegarhq.Sober)은 남겨 두므로 다시 설치하면 그대로 쓸 수 있습니다." }
        onAccepted: { close(); app.job = "remove"; app.frac = -1; app.line = "제거하는 중…"
            sys.spawn("sober-remove", ["flatpak", "uninstall", "-y", "--noninteractive", app.scopeArg(), "org.vinegarhq.Sober"]) }
    }
}
