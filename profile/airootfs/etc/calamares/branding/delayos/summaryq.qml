// 하는 일: 설치 전에 고른 내용을 확인하는 페이지예요.
// 부르는 곳: Calamares summaryq 모듈 (settings.conf의 show 단계, 설치 시작 직전).
// 8. Ready to install (ui-spec §11.2): ~1 s "선택한 내용을 확인하는 중…" spinner, then a checklist.
import io.calamares.core 1.0
import io.calamares.ui 1.0
import QtQuick
import DelayUI
import QtQml

Rectangle {
    id: page
    DelayStyle { id: ts }
    InstallSizes { id: sizes }
    color: ts.bg
    anchors.fill: parent

    property bool checking: true
    property var rows: []
    property string warn: ""          // data-loss note for the chosen drive option (build())
    property bool warnDanger: true

    function gs(k, d) { return Global.contains(k) ? Global.value(k) : d }

    function build() {
        var r = []
        var fs = page.fsType
        var lite = gs("delayos_edition", "full") === "lite"
        var gb = fs === "" ? 0 : (fs === "btrfs" ? (lite ? sizes.liteGb : sizes.fullGb) : (lite ? sizes.litePlainGb : sizes.fullPlainGb))
        // (no file-system name on the main path: it is always btrfs there; other ones get their own row below)
        r.push(Tr.t("선택한 드라이브에 DelayOS를 설치합니다. 드라이브 단계에서 고른 방식대로 디스크가 준비됩니다.")
               + (gb > 0 ? Tr.t(" 디스크를 약 %1GB 사용합니다.").replace("%1", gb.toFixed(1)) : ""))
        // Calamares' own summary text never mentions encryption. The partition page keeps the
        // passphrase in GlobalStorage (obscured) only while "암호화 시스템" is ticked.
        if (gs("luksPassphrase", "") !== "")
            r.push(Tr.t("디스크 암호화(LUKS2)를 사용합니다. PC를 켤 때마다 설치 때 정한 디스크 암호를 입력해야 하며, 암호를 잊으면 데이터를 되찾을 수 없습니다."))
        if (fs !== "" && fs !== "btrfs")
            r.push(Tr.t("%1 파일 시스템에서는 스냅샷, '이전 상태로 되돌리기', '이 PC 초기화'와 복구 파티션을 쓸 수 없습니다. 이 기능을 쓰려면 드라이브 단계에서 btrfs(기본값)를 고르세요.").replace("%1", fs))
        // edition page (notesqml.qml)
        r.push(lite ? Tr.t("Lite 에디션: Windows 앱은 Wine으로 실행됩니다. 게임용 Proton, Steam, Android 앱은 나중에 Store에서 추가할 수 있습니다.")
                    : Tr.t("Full 에디션: Windows 앱과 게임(Wine + Proton), Steam, Android 앱, 다른 Linux 시스템의 앱이 들어 있습니다."))
        var user = gs("username", "")
        if (user !== "")
            r.push(Tr.t("\"%1\" 계정이 만들어집니다.").replace("%1", () => user))
        if (JSON.stringify(r) !== JSON.stringify(rows))
            rows = r
        // What happens to the data on the drive, Windows Setup style. partitionChoices.install is written by
        // Calamares' partition module (Config::updateGlobalStorage: none / alongside / erase / replace / manual);
        // an older Calamares without it shows no box.
        var pc = gs("partitionChoices", null), how = pc && pc.install ? String(pc.install) : ""
        var w = "", danger = true
        if (how === "erase")
            w = Tr.t("선택한 드라이브의 모든 내용(Windows, 문서, 사진 포함)이 지워지며 되돌릴 수 없습니다. 필요한 파일은 지금 USB 메모리 등에 복사해 두세요.")
        else if (how === "replace")
            w = Tr.t("선택한 영역의 내용이 모두 지워지며 되돌릴 수 없습니다. 필요한 파일은 지금 다른 곳에 복사해 두세요.")
        else if (how === "manual")
            w = Tr.t("직접 지정한 대로 디스크가 바뀝니다. 포맷하도록 지정한 영역의 내용은 지워집니다.")
        else if (how === "alongside") {
            w = Tr.t("Windows와 파일은 그대로 남습니다. DelayOS가 쓸 공간만 나누어 씁니다. 그래도 중요한 파일은 미리 백업해 두는 것이 좋습니다.")
            danger = false
        }
        if (w !== warn) warn = w
        if (danger !== warnDanger) warnDanger = danger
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
        Text { text: Tr.t("설치 준비 완료"); color: ts.text1; font.family: ts.font; font.pixelSize: 28; font.weight: Font.DemiBold }
        Item { width: 1; height: 8 }
        Text {
            text: Tr.t("진행될 작업은 다음과 같습니다. '지금 설치'를 누르기 전에는 아무것도 바뀌지 않습니다.")
            color: ts.text2; font.family: ts.font; font.pixelSize: 14
        }
        Item { width: 1; height: 18 }

        Rectangle {
            visible: !page.checking && page.warn !== ""
            width: 640; height: warnText.implicitHeight + 24; radius: 10
            color: page.warnDanger ? Qt.rgba(0.85, 0.25, 0.25, 0.16) : ts.accentSoft
            border.width: 1
            border.color: page.warnDanger ? Qt.rgba(0.95, 0.35, 0.35, 0.55) : ts.accentDim
            Text {
                id: warnText
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: 640 - 32; wrapMode: Text.WordWrap
                text: page.warn
                color: page.warnDanger ? "#FFB4B0" : ts.text1
                font.family: ts.font; font.pixelSize: 14; font.weight: page.warnDanger ? Font.DemiBold : Font.Normal
            }
        }
        Item { width: 1; height: page.warn !== "" && !page.checking ? 14 : 0 }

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
        Text { text: Tr.t("선택한 내용을 확인하는 중…"); color: ts.text2; font.family: ts.font; font.pixelSize: 14 }
    }

    function onActivate() { checking = true; t.restart() }
    function onLeave() {}
}
