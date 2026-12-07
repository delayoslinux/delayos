// 하는 일: 셸 팝업이 같이 쓰는 치수(바 높이, 여백)와 앱 목록(apps: DelayOS 앱 → KDE 대체 앱)을 모아 둔 곳이에요.
// 부르는 곳: 싱글턴(DelayShell/qmldir). 팝업 플라스모이드의 main.qml 들, AppLaunch.qml, StartPanel.qml, CommandBar.qml.
pragma Singleton
import QtQuick
import DelayUI

// Shell geometry shared by the DelayOS popups (docs/ko/ui-spec.md §3-§7, 1080p logical px).
// The dock and top bar are drawn by the shell-bar stream; these numbers must match theirs.
QtObject {
    readonly property int topBarHeight: 28
    readonly property int dockHeight: 47
    readonly property int dockGap: 17          // dock bottom edge -> screen bottom
    readonly property int dockTop: dockHeight + dockGap   // distance of the dock top from the screen bottom
    readonly property int edgeMargin: 12        // CC / calendar / clipboard right margin
    readonly property int popupTop: 38          // CC / calendar top (10 px under the top bar)
    readonly property int taskbarTop: 53        // taskbar layout: CC / calendar bottom edge above the screen bottom (43 px bar + 10)
    readonly property string iconDir: "/usr/share/delayos/shell/icons/"

    // Desktop ids of the DelayOS apps (apps-core / apps-system streams) and KDE fallbacks
    readonly property var apps: ({
        files:      ["org.delayos.Files.desktop", "org.kde.dolphin.desktop"],
        store:      ["org.delayos.Store.desktop", "org.kde.discover.desktop"],
        notepad:    ["org.delayos.Notepad.desktop", "org.kde.kwrite.desktop", "org.kde.kate.desktop"],
        calculator: ["org.delayos.Calculator.desktop", "org.kde.kcalc.desktop"],
        settings:   ["org.delayos.Settings.desktop", "systemsettings.desktop"],
        taskmanager:["org.delayos.TaskManager.desktop", "org.kde.plasma-systemmonitor.desktop"],
        android:    ["org.delayos.AndroidApps.desktop", "delay-android.desktop", "waydroid.desktop"],
        terminal:   ["org.delayos.Terminal.desktop", "org.kde.konsole.desktop"],
        snip:       ["org.delayos.Snip.desktop", "org.kde.spectacle.desktop"],
        drivers:    ["org.delayos.Drivers.desktop"],
        welcome:    ["org.delayos.Welcome.desktop", "org.kde.plasma-welcome.desktop"]
    })
    // Korean labels used when only a KDE fallback is installed
    readonly property var appLabels: ({
        files: Tr.t("파일 탐색기"), store: Tr.t("딜레이스토어"), notepad: Tr.t("메모장"), calculator: Tr.t("계산기"),
        settings: Tr.t("설정"), taskmanager: Tr.t("작업 관리자"), android: Tr.t("Android 앱"), terminal: Tr.t("터미널"),
        snip: Tr.t("캡처 도구"), drivers: Tr.t("드라이버"), welcome: Tr.t("시작하기")
    })
}
