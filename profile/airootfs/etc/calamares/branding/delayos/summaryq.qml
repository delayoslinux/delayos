// 8. Ready to install (ui-spec §11.2): ~1 s "선택한 내용을 확인하는 중…" spinner, then a checklist.
import io.calamares.core 1.0
import io.calamares.ui 1.0
import QtQuick
import QtQml

Rectangle {
    id: page
    DelayStyle { id: ts }
    InstallSizes { id: sizes }
    color: ts.bg
    anchors.fill: parent

    property bool checking: true
    property var rows: []

    function gs(k, d) { return Global.contains(k) ? Global.value(k) : d }

    function build() {
        var r = []
        var minimal = gs("delayos_software", "recommended") === "minimal"
        var fs = page.fsType
        var gb = fs === "" ? 0 : (fs === "btrfs" ? (minimal ? sizes.minimalGb : sizes.fullGb) : (minimal ? sizes.minimalPlainGb : sizes.fullPlainGb))
        r.push("선택한 드라이브에 DelayOS를 설치합니다. 드라이브 단계에서 고른 방식대로 디스크가 준비됩니다."
               + (gb > 0 ? " 파일 시스템은 " + fs + "이고 디스크를 약 " + gb.toFixed(1) + "GB 사용합니다." : ""))
        // Calamares' own summary text never mentions encryption. The partition page keeps the
        // passphrase in GlobalStorage (obscured) only while "암호화 시스템" is ticked.
        if (gs("luksPassphrase", "") !== "")
            r.push("디스크 암호화(LUKS2)를 사용합니다. PC를 켤 때마다 설치 때 정한 디스크 암호를 입력해야 하며, 암호를 잊으면 데이터를 되찾을 수 없습니다.")
        if (fs !== "" && fs !== "btrfs")
            r.push(fs + " 파일 시스템에서는 스냅샷, '이전 상태로 되돌리기', '이 PC 초기화'와 복구 파티션을 쓸 수 없습니다. 이 기능을 쓰려면 드라이브 단계에서 btrfs(기본값)를 고르세요.")
        if (minimal)
            r.push("최소 설치: 데스크톱, 파일 탐색기, 설정, Store, 터미널, 계산기, 한글 입력, 드라이버, 게이밍 모드만 설치되고 성능 모드는 '최소'로 시작합니다. 나머지는 Store에서 추가하거나 '추천 구성 다시 설치'로 한 번에 설치할 수 있습니다.")
        else
            r.push("추천 설치(전체): 웹 브라우저, Windows 게임 지원(Wine, Proton), Android 앱(Waydroid), Store와 Flatpak, DelayStrap, 사무·동영상 앱과 모든 효과가 포함됩니다.")
        if (gs("delayos_software", "recommended") !== "minimal")
            r.push("Windows 및 Android 앱 지원은 처음 로그인할 때 추가할 수 있습니다.")
        if (gs("delayos_win_enable", false) === true)
            r.push("Windows 게임 지원: 보이지 않는 파티션(" + gs("delayos_win_size_gb", 100) + "GB)에 Windows 11 " + (gs("delayos_win_edition", "home") === "pro" ? "Pro" : "Home") + "을 설치합니다. "
                   + (gs("delayos_win_iso", "") !== "" ? (gs("delayos_win_iso_bundled", false) === true ? "이 USB에 들어 있는 Windows ISO를 사용합니다(다운로드 없음). " : "직접 지정한 Windows ISO(" + gs("delayos_win_iso", "") + ")를 사용합니다. ")
                      + "Microsoft 공식 파일로 확인되지 않으면 확인 없이 그대로 설치하고 게이밍 정리는 " + (gs("delayos_win_cleanup", "auto") === "on" ? "적용합니다. " : "건너뜁니다. ")
                                                       : "Windows 설치 파일은 Microsoft에서 받습니다(이미 받기 시작했습니다). 인터넷이 느리면 설치가 그만큼 길어집니다. " + (gs("delayos_win_cleanup", "auto") === "off" ? "" : "게이밍 정리(기본 앱·광고·불필요한 백그라운드 기능 끄기)를 적용합니다. "))
                   + "Windows는 DelayOS와 함께 설치되고, 다시 시작하면 Windows 첫 설정이 자동으로 한 번 진행됩니다(몇 분).")
        var user = gs("username", "")
        if (user !== "")
            r.push("\"" + user + "\" 계정이 만들어집니다.")
        if (JSON.stringify(r) !== JSON.stringify(rows))
            rows = r
    }

    // File system of the new system partition, read out of the partition step's summary text (the
    // only place that has the choice before the installation runs): the line that names the product
    // ("새로운 xfs 시스템 파티션에 DelayOS을 설치합니다"), else the only file system that is named.
    property string fsType: ""
    function readFs(msg) {
        var lines = String(msg).split(/<br\s*\/?>/i), all = {}, n = 0, hit = ""
        for (var i = 0; i < lines.length; i++) {
            var m = lines[i].replace(/<[^>]*>/g, "").match(/\b(btrfs|ext4|xfs)\b/i)
            if (!m) continue
            var f = m[1].toLowerCase()
            if (!all[f]) { all[f] = true; n++ }
            if (lines[i].indexOf("DelayOS") >= 0) hit = f
        }
        if (hit === "" && n === 1) for (var k in all) hit = k
        return hit
    }
    Instantiator {
        model: (typeof config !== "undefined" && config) ? config.summaryModel : null
        delegate: QtObject {
            property string msg: model.message
            Component.onCompleted: { var f = page.readFs(msg); if (f !== "") page.fsType = f }
        }
        onObjectRemoved: page.fsType = ""
    }

    Timer { id: t; interval: 1000; running: true; repeat: true; onTriggered: { page.build(); page.checking = false } }
    // Calamares' summaryq view step never calls the QML onActivate() (its C++ onActivate only
    // refreshes the summary model), so the spinner stayed forever. The model reset is the
    // "page was entered" signal; the Timer above keeps running as a fallback and keeps the rows current.
    Connections {
        target: (typeof config !== "undefined" && config) ? config.summaryModel : null
        ignoreUnknownSignals: true
        function onModelReset() { page.onActivate() }
    }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 8
        width: 640
        spacing: 0
        Text { text: "설치 준비 완료"; color: ts.text1; font.family: ts.font; font.pixelSize: 28; font.weight: Font.DemiBold }
        Item { width: 1; height: 8 }
        Text {
            text: "진행될 작업은 다음과 같습니다. '지금 설치'를 누르기 전에는 아무것도 바뀌지 않습니다."
            color: ts.text2; font.family: ts.font; font.pixelSize: 14
        }
        Item { width: 1; height: 18 }

        Column {
            visible: !page.checking
            spacing: 12
            Repeater {
                model: page.rows
                Row {
                    spacing: 12
                    Rectangle {
                        width: 22; height: 22; radius: 11
                        color: ts.accentSoft
                        Image { anchors.centerIn: parent; width: 13; height: 13; sourceSize: Qt.size(26, 26); source: "file://" + ts.icons + "delayos-sym-check.svg"; opacity: 0.9 }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 600; wrapMode: Text.WordWrap
                        text: modelData; color: ts.text1; font.family: ts.font; font.pixelSize: 14
                    }
                }
            }
        }
    }

    // spinner
    Column {
        visible: page.checking
        anchors.centerIn: parent
        anchors.verticalCenterOffset: -30
        spacing: 14
        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 32; height: 32
            Rectangle { anchors.fill: parent; radius: 16; color: "transparent"; border.width: 3; border.color: ts.track }
            Canvas {
                id: arc
                anchors.fill: parent
                onPaint: {
                    var c = getContext("2d"); c.reset()
                    c.lineWidth = 3; c.strokeStyle = ts.accent; c.lineCap = "round"
                    c.beginPath(); c.arc(16, 16, 14.5, 0, Math.PI * 0.6); c.stroke()
                }
                RotationAnimation on rotation { from: 0; to: 360; duration: 800; loops: Animation.Infinite; running: page.checking }
            }
        }
        Text { text: "선택한 내용을 확인하는 중…"; color: ts.text2; font.family: ts.font; font.pixelSize: 14 }
    }

    function onActivate() { checking = true; t.restart() }
    function onLeave() {}
}
