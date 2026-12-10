// 하는 일: 관리자 페이지예요 — Sober 설치·업데이트·복구·제거, 저장 공간 보기.
// 부르는 곳: main.qml 의 페이지 Loader(files.manager), 마법사 5단계(Wizard.qml).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// 관리자: the clients DelayStrap manages. Only Roblox Player in Sober: Sober has no Studio (VinegarHQ points to
// Vinegar), and old "classic" clients / regional builds are not offered (docs/ko/delaystrap.md).
Page {
    id: pg
    icon: "g:hdd"
    title: qsTr("관리자")
    subtitle: qsTr("Roblox 클라이언트를 설치하고 업데이트하고 복구합니다.")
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
                        SText { role: "sub"; text: app.st.installed ? qsTr("설치됨 · Sober ") + (app.st.version || "?") + (app.st.system ? qsTr(" · 시스템 설치") : qsTr(" · 사용자 설치")) : qsTr("설치되지 않음") } } }
                SProgress { visible: app.job !== ""; Layout.fillWidth: true; value: Math.max(0, app.frac); indeterminate: app.frac < 0 }
                SText { visible: app.job !== ""; text: app.line; role: "sub"; Layout.fillWidth: true; elide: Text.ElideRight }
                SText { visible: app.job === "" && app.updateState !== ""; role: "sub"
                        text: app.updateState === "checking" ? qsTr("업데이트 확인 중…") : app.updateState === "available" ? qsTr("업데이트가 있습니다") : qsTr("최신 버전입니다") }
                Item { Layout.fillHeight: true }
                Flow { Layout.fillWidth: true; spacing: 8
                    // 설치 대화상자는 HomePage 안에 있어요. HomePage 가 떠 있을 때만 이 숫자(installAsk)가 바뀐 걸 듣고 열어요
                    SButton { visible: !app.st.installed; kind: "accent"; text: qsTr("설치"); icon: "g:package"; enabled: app.job === ""; onClicked: { app.wizard = false; app.go("home"); Qt.callLater(function() { app.installAsk++ }) } }   // 12-10: the dialog lives in HomePage, which only exists while it is shown
                    SButton { visible: app.st.installed; kind: app.updateState === "available" ? "accent" : "ghost"; text: app.updateState === "available" ? qsTr("업데이트") : qsTr("업데이트 확인")
                              enabled: app.job === ""; busy: app.updateState === "checking"; onClicked: app.updateState === "available" ? app.updateSober() : app.checkUpdate() }
                    SButton { visible: app.st.installed; text: qsTr("복구"); enabled: app.job === ""; onClicked: repairDlg.open() }
                    SButton { visible: app.st.installed; kind: "danger"; text: qsTr("제거"); enabled: app.job === ""; onClicked: removeDlg.open() } }
            }
        }
        Rectangle {
            Layout.preferredWidth: 260; Layout.preferredHeight: 200; radius: Theme.rMd; color: Theme.card
            ColumnLayout {
                x: 16; y: 16; width: parent.width - 32; spacing: 6
                SText { text: qsTr("저장 공간"); font.weight: Font.DemiBold }
                Repeater {
                    model: [[qsTr("Roblox 앱과 로그인"), "data"], [qsTr("캐시"), "cache"], [qsTr("설정"), "config"], [qsTr("모드"), "overlay"]]
                    RowLayout { Layout.fillWidth: true
                        SText { text: modelData[0]; role: "sub"; Layout.fillWidth: true }
                        SText { text: pg.disk ? pg.mb(pg.disk[modelData[1]]) : "…"; role: "sub" } }
                }
                Item { Layout.fillHeight: true }
                SButton { text: qsTr("폴더 열기"); onClicked: sys.openUrl("file://" + (pg.disk ? pg.disk.var : "")) }
            }
        }
    }
    SText { role: "sub"; Layout.fillWidth: true; Layout.topMargin: 8; wrapMode: Text.Wrap
        text: qsTr("Sober는 Flathub에서 업데이트되고, Roblox 앱(APK)은 Sober가 필요한 버전을 직접 내려받습니다. 배포 채널 선택은 Sober가 지원하지 않습니다.") }

    SDialog {
        id: repairDlg; parent: app.contentItem; title: qsTr("Sober 복구"); acceptText: qsTr("다시 설치")
        SText { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("Flathub에서 Sober를 다시 설치합니다. 설정과 로그인 정보, 내려받은 Roblox는 그대로 둡니다.") }
        onAccepted: { close(); app.repairSober() }
    }
    SDialog {
        id: removeDlg; parent: app.contentItem; title: qsTr("Sober 제거"); acceptText: qsTr("제거"); acceptKind: "danger"
        SText { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("Sober 프로그램을 제거합니다. 로그인 정보와 설정(~/.var/app/org.vinegarhq.Sober)은 남겨 두므로 다시 설치하면 그대로 쓸 수 있습니다.") }
        onAccepted: { close(); app.job = "remove"; app.frac = -1; app.line = qsTr("제거하는 중…")
            sys.spawn("sober-remove", ["flatpak", "uninstall", "-y", "--noninteractive", app.scopeArg(), "org.vinegarhq.Sober"]) }
    }
}
