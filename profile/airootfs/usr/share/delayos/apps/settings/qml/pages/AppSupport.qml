import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../components"
import "../controls"

// 앱 호환성 (was 앱 지원 before round 17; Windows 프로그램 및 Android): Delay Engine, Android, Mac (preview), apps from other
// Linux systems (plain words; Distrobox/Podman only in the "고급" row), anti-cheat. Lite edition: Proton for games is one
// click here (delay-sys-helper proton-install), Linux app support too.
SPage {
    id: pg
    property var st: ({ windows: {}, android: {}, mac: {}, linux: { boxes: [] } })
    property var eac: ({ items: [], ready: false, playable: false, mock: true, state: "", summary: "", next_step: "", epic: "", mode: "", modes: {} })
    // anti-cheat mode shown and set up: "" = what delay-eac reports (running / installed mode)
    readonly property var eacModes: ["cachyos", "delayos"]
    readonly property var eacModeNames: [qsTr("CachyOS 서명 커널 (Epic 협력 배포판)"), qsTr("DelayOS 키 (Epic 승인 대기)")]
    property string eacMode: ""
    readonly property bool eacCy: pg.eac.mode === "cachyos"
    property string job: ""
    property string jobLine: ""
    function load() {
        win.call("sb.appsupport.status", [], function(r) { if (r && !r.error) pg.st = r })
        win.call("sb.appsupport.eac", [pg.eacMode], function(r) { if (r && r.items) pg.eac = r })
    }
    function install(id, pkgs) { job = id; jobLine = qsTr("설치를 준비하는 중…"); sys.spawn("as-" + id, ["pkexec", sys.helper(), "install"].concat(pkgs)) }
    // Proton for games: proton-delayos (umu-launcher on a CPU without x86-64-v3), install medium first, then network
    function installProton() { job = "win"; jobLine = qsTr("설치를 준비하는 중…"); sys.spawn("as-win", ["pkexec", sys.helper(), "proton-install"]) }
    function refresh() { load() }
    Connections {
        target: sys
        function onProcLine(id, l) { if (id.indexOf("as-") === 0) pg.jobLine = l }
        function onProcDone(id, code) {
            if (id.indexOf("as-") !== 0) return
            pg.job = ""; pg.load()
            if (code === 0) win.toast(qsTr("완료했습니다"), "g:check")
            else if (code !== 126 && code !== 127) win.toast(qsTr("작업을 완료하지 못했습니다"), "g:cross")      // 126/127: the password prompt was cancelled
        }
    }

    // ---- Windows -----------------------------------------------------------
    SHeader { text: qsTr("Windows 프로그램"); property string key: "windows"; function highlight() {} }
    SRow {
        icon: "window-duplicate"; iconColor: "#24A77A"
        title: qsTr("딜레이엔진")
        subtitle: pg.st.windows.wine ? (qsTr("설치됨 · ") + pg.st.windows.wine + (pg.st.windows.proton ? " · Proton" : qsTr(" · Proton 없음 (Wine으로 실행)")) + qsTr(". .exe와 .msi 파일을 두 번 클릭하면 실행됩니다."))
                                     : qsTr("Windows 프로그램(.exe, .msi)을 실행하려면 설치하세요")
        Row { spacing: 8
            SText { visible: pg.job === "win"; text: pg.jobLine; role: "sub"; width: 220; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignRight }
            SButton {
                visible: !pg.st.windows.wine || !pg.st.windows.proton
                text: pg.st.windows.wine ? qsTr("Proton 설치 (게임용)") : qsTr("설치"); kind: "accent"; busy: pg.job === "win"; enabled: pg.job === ""
                onClicked: {
                    if (pg.st.windows.wine) pg.installProton()
                    else pg.install("win", ["wine-staging", "wine-mono", "wine-gecko", "winetricks", "lib32-vulkan-icd-loader"])
                }
            }
        }
    }
    SRow {
        visible: !!pg.st.windows.wine
        icon: "folder"; title: qsTr("Windows 프로그램 폴더"); subtitle: "~/.local/share/delay/windows/drive_c"
        chevron: true; onClicked: sys.openUrl("file://" + win.me.home + "/.local/share/delay/windows/drive_c")
    }
    SRow {
        visible: !!pg.st.windows.wine
        icon: "configure"; title: qsTr("Windows 호환성 설정"); subtitle: qsTr("Windows 버전, 그래픽, 라이브러리 (winecfg)")
        chevron: true; onClicked: sys.detach(["sh", "-c", "mkdir -p \"$1\" && WINEPREFIX=\"$1\" WINEDEBUG=-all exec winecfg 2>/dev/null", "winecfg", win.me.home + "/.local/share/delay/windows"])
    }
    SRow {
        // the Delay Engine's own window: Proton (default) or Wine per program (apps/winengine/runtimes.py)
        visible: !!pg.st.windows.wine
        icon: "view-list-details"; title: qsTr("앱별 실행 방식"); subtitle: pg.st.windows.proton ? qsTr("프로그램마다 Proton 또는 Wine을 고릅니다") : qsTr("Proton이 없어 모든 프로그램이 Wine으로 실행됩니다")
        chevron: true; onClicked: sys.detach(["delay-winengine", "--settings"])
    }

    // ---- Anti-cheat --------------------------------------------------------
    Item { height: 8; Layout.fillWidth: true }
    SExpander {
        key: "eac"
        icon: "g:shield"; iconColor: pg.eac.playable ? Theme.success : pg.eac.ready ? "#E6A817" : Theme.accent
        title: qsTr("안티치트 (EAC Linux v2)")
        subtitle: pg.eac.summary !== "" ? pg.eac.summary
                : pg.eac.ready ? qsTr("준비됨 · 안티치트가 필요한 게임을 실행할 수 있습니다")
                : qsTr("안티치트를 쓰는 게임은 아래 요구 사항 8개가 모두 충족되어야 합니다") + (pg.eac.mock ? qsTr(" (delay-eac 없음: 추정값)") : "")
        expanded: !pg.eac.playable
        RowLayout {
            Layout.fillWidth: true; Layout.leftMargin: 48; spacing: 10
            visible: !pg.eac.mock
            SText { text: qsTr("방식"); font.pixelSize: 13 }
            SDropdown {
                implicitWidth: 300
                model: pg.eacModeNames.map(function(n, i) {
                    var m = (pg.eac.modes || {})[pg.eacModes[i]] || {}
                    return n + (m.running ? qsTr(" · 실행 중") : m.installed ? qsTr(" · 설치됨") : "")
                })
                currentIndex: Math.max(0, pg.eacModes.indexOf(pg.eac.mode))
                enabled: pg.job === ""
                onActivated: (i) => { pg.eacMode = pg.eacModes[i]; pg.eac = Object.assign({}, pg.eac, { mode: pg.eacMode }); pg.load() }
            }
            Item { Layout.fillWidth: true }
        }
        SText { visible: (pg.eac.next_step || pg.eac.epic || "") !== ""; text: pg.eac.next_step || pg.eac.epic || ""; Layout.fillWidth: true; Layout.leftMargin: 48; wrapMode: Text.Wrap; font.pixelSize: 13 }
        SText { visible: pg.eacCy && pg.eac.next_step !== "" && pg.eac.epic !== ""; text: pg.eac.epic; role: "sub"; Layout.fillWidth: true; Layout.leftMargin: 48; wrapMode: Text.Wrap }
        Grid {
            Layout.fillWidth: true
            Layout.leftMargin: 48
            columns: 2
            columnSpacing: 40
            rowSpacing: 10
            SListIn { repeater: eacRep }        // the eight checks arrive with sb.appsupport.eac: they cascade in
            Repeater {
                id: eacRep
                model: pg.eac.items
                Row {
                    spacing: 10
                    width: 260
                    readonly property string st: modelData.status || (modelData.ok ? "ok" : "fail")
                    readonly property color c: st === "ok" ? Theme.success : st === "warn" || st === "pending" ? "#E6A817" : st === "fail" ? "#E5484D" : Theme.text3
                    Rectangle {
                        width: 18; height: 18; radius: 9
                        color: Qt.rgba(parent.c.r, parent.c.g, parent.c.b, 0.18)
                        anchors.top: parent.top
                        SIcon { anchors.centerIn: parent; size: 11; tint: parent.parent.c
                            name: parent.parent.st === "ok" || parent.parent.st === "warn" ? "g:check" : parent.parent.st === "fail" ? "g:cross" : parent.parent.st === "pending" ? "clock" : "list-remove" }
                    }
                    Column {
                        width: 232
                        SText { text: modelData.label + (parent.parent.st === "pending" ? qsTr(" (다시 시작 후)") : parent.parent.st === "not_required" ? qsTr(" (필요 없음)") : ""); font.pixelSize: 13; color: modelData.known ? Theme.text1 : Theme.text2; width: parent.width }
                        SText { visible: text !== ""; text: parent.parent.st === "fail" && modelData.fix ? modelData.fix : ""; role: "sub"; width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 3 }
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true; Layout.leftMargin: 48; Layout.topMargin: 6
            visible: ["unsupported", "ready", "ready_waiting_epic"].indexOf(pg.eac.state) < 0
            SText {
                role: "sub"; Layout.fillWidth: true; wrapMode: Text.Wrap
                text: pg.eac.state === "mok_pending" ? qsTr("다시 시작하면 파란 화면(MokManager)에서 'Enroll MOK'를 고르고 설정 때 정한 암호를 입력하세요.")
                    : pg.eac.state === "firmware_required" ? qsTr("BIOS에서 보안 부팅, TPM, IOMMU를 켜야 합니다.")
                    : pg.eac.state === "keys_required" ? qsTr("BIOS에서 보안 부팅 키를 지워 설정 모드(Setup Mode)로 바꾸고(보안 부팅은 끈 채로) 돌아와서 '키 등록'을 누르세요. Microsoft 키는 함께 다시 등록됩니다.")
                    : pg.eac.state === "keys_ready" ? qsTr("펌웨어가 설정 모드입니다. 내 키, Microsoft 키, CachyOS EAC CA를 등록한 뒤 BIOS에서 보안 부팅을 켜세요.")
                    : pg.eac.state === "reboot_required" ? (pg.eacCy ? qsTr("모든 준비가 끝났습니다. 다음 한 번만 CachyOS EAC 커널로 다시 시작합니다.") : qsTr("모든 준비가 끝났습니다. 안티치트 모드로 다시 시작하세요."))
                    : pg.eacCy ? qsTr("설정하면 CachyOS가 서명한 커널과 부트로더를 수정 없이 설치하고 보안 부팅 키 등록을 안내합니다.")
                    : qsTr("설정하면 안티치트 커널과 보안 부팅 키를 설치한 뒤 다시 시작합니다.")
            }
            SButton {
                kind: "accent"; implicitHeight: 32; busy: pg.job === "eac"; enabled: pg.job === ""
                text: pg.eac.state === "mok_pending" ? qsTr("다시 시작") : pg.eac.state === "firmware_required" || pg.eac.state === "keys_required" ? qsTr("BIOS 설정 열기")
                    : pg.eac.state === "keys_ready" ? qsTr("키 등록")
                    : pg.eac.state === "reboot_required" ? (pg.eacCy ? qsTr("CachyOS EAC로 다시 시작") : qsTr("안티치트 모드로 다시 시작")) : qsTr("안티치트 모드 설정")
                onClicked: {
                    var cy = pg.eacCy ? ["--cachyos"] : []
                    if (pg.eac.state === "mok_pending") sys.detach(["systemctl", "reboot"])
                    else if (pg.eac.state === "firmware_required" || pg.eac.state === "keys_required") sys.detach(["systemctl", "reboot", "--firmware-setup"])
                    else if (pg.eac.state === "reboot_required") sys.detach(["pkexec", "delay-eac", "boot"].concat(cy))
                    else { pg.job = "eac"; pg.jobLine = ""; sys.spawn("as-eac", ["konsole", "--hide-menubar", "-e", "pkexec", "/usr/local/bin/delay-eac", "setup"].concat(cy)) }
                }
            }
        }
    }
    // ---- Android -----------------------------------------------------------
    SHeader { text: qsTr("Android 앱"); property string key: "android"; function highlight() {} }
    SRow {
        icon: "phone"; iconColor: "#3DDC84"
        title: qsTr("Android 앱")
        subtitle: !pg.st.android.installed ? qsTr("Android 앱 지원이 설치되어 있지 않습니다")
                : !pg.st.android.initialized ? qsTr("DelayOS에서 Android 앱 실행: Android와 Google Play를 설정하고 .apk 파일을 설치합니다")
                : pg.st.android.running ? qsTr("실행 중 · Google Play 사용 가능") : qsTr("설정됨 · Google Play 사용 가능")
        Row { spacing: 8
            SButton { visible: !pg.st.android.installed; text: qsTr("설치"); kind: "accent"; busy: pg.job === "and"; enabled: pg.job === ""; onClicked: pg.install("and", ["waydroid"]) }
            SButton { visible: !!pg.st.android.installed; text: pg.st.android.initialized ? qsTr("열기") : qsTr("설정"); kind: pg.st.android.initialized ? "ghost" : "accent"; onClicked: sys.detach(["delay-android-apps"]) }
        }
    }
    SRow {
        visible: !!pg.st.android.initialized
        icon: "g:apk"; title: qsTr(".apk 파일 설치"); subtitle: qsTr("다운로드한 Android 앱 설치")
        SButton { text: qsTr("파일 찾아보기"); onClicked: apkPicker.open() }
    }
    SRow { icon: "input-keyboard"; title: qsTr("키 매핑"); subtitle: qsTr("키보드와 마우스로 Android 게임 플레이"); chevron: true; onClicked: pg.navigate("keymapping") }

    // ---- Mac / Linux -------------------------------------------------------
    SHeader { text: qsTr("기타") }
    SRow {
        icon: "g:mac"; title: qsTr("Mac 앱")
        subtitle: qsTr("Mac 앱은 그대로 실행되지 않습니다. .dmg·.pkg 파일을 두 번 클릭하면 Linux·Windows·웹 버전을 찾아 줍니다.")
        SButton { text: qsTr("Mac에서 쓰던 앱 찾기"); onClicked: sys.detach(["delay-store", "--mac"]) }
    }
    SRow {
        icon: "g:terminal"; title: qsTr("다른 Linux 시스템의 앱")
        subtitle: pg.st.linux.distrobox ? qsTr("Linux 앱 지원 설치됨 · .deb, .rpm 파일을 두 번 클릭하면 설치할 수 있습니다")
                                       : qsTr("Debian, Ubuntu, Fedora용 앱(.deb, .rpm)을 쓰려면 'Linux 앱 지원'을 한 번 설치하세요")
        Row { spacing: 8
            SText { visible: pg.job === "lnx"; text: pg.jobLine; role: "sub"; width: 220; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignRight }
            SButton { visible: !pg.st.linux.distrobox; text: qsTr("설치 (한 번 클릭)"); kind: "accent"; busy: pg.job === "lnx"; enabled: pg.job === ""; onClicked: pg.install("lnx", ["distrobox", "podman", "fuse-overlayfs"]) }
            SButton { visible: !!pg.st.linux.distrobox; text: qsTr("Store에서 찾기"); onClicked: sys.detach(["delay-store", "--linux"]) }
        }
    }
    SRow {
        // technical details only here (the friend's rule: no container words in the normal UI)
        visible: !!pg.st.linux.distrobox
        icon: "dialog-information"; title: qsTr("고급")
        subtitle: qsTr("Linux 앱 지원은 Distrobox와 Podman으로 동작합니다") + (pg.st.linux.boxes.length ? " · " + pg.st.linux.boxes.join(", ") : "")
    }

    Loader {
        id: apkLoader; active: false
        sourceComponent: Component {
            FileDialogShim {
                title: qsTr("Android 앱 선택")
                nameFilters: [qsTr("Android 앱 (*.apk *.xapk)")]
                onPicked: (p) => sys.detach(["delay-open", p])
            }
        }
    }
    QtObject { id: apkPicker; function open() { apkLoader.active = true; apkLoader.item.open() } }
}
