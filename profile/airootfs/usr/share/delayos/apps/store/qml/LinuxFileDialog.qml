// 하는 일: .deb / .rpm 파일을 두 번 눌렀을 때 "설치할까요?"를 묻고 진행 상황을 보여 주는 창이에요.
// 부르는 곳: store/qml/main.qml (id: lxFileDlg, "delay-store --linux-file 파일"로 열려요)
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// A double-clicked .deb / .rpm (delay-open -> delay-store --linux-file FILE -> win.handleArgs -> start(FILE)).
//   ask       Linux app support is there: 설치 / 취소
//   need      it is not (Lite): one button installs it (installer job "__linuxsupport__": distrobox podman
//             fuse-overlayfs through pkexec delay-sys-helper install) and goes straight on with the file
//   support   that job runs (progress from store.jobs)
//   install   `delay-linuxapp install-file FILE [debian]` runs (its "@@ percent text" lines; .rpm -> Fedora)
//   done / failed
// Closing the dialog while something runs does not stop it: the end is a toast then.
SDialog {
    id: dlg
    property string file: ""
    property string phase: "ask"
    property real frac: 0
    property string status: ""
    property string err: ""
    readonly property string fname: file.split("/").pop()
    readonly property var supJob: store.jobs["__linuxsupport__"]
    readonly property bool working: phase === "support" || phase === "install"
    cardWidth: 460

    // 순서: 묻기(ask) → 지원 기능이 없으면 먼저 설치(need → support) → 파일 설치(install) → 끝(done / failed)
    function start(f) {
        if (working) {          // one at a time; delay-linuxapp would wait for the first anyway
            toast.show(qsTr("다른 Linux 앱을 설치하는 중입니다. 끝난 뒤 다시 열어 주세요."), "g:cross")
            open()
            return
        }
        file = f; err = ""; status = ""; frac = 0
        phase = "ask"
        open()
        // Linux app support (distrobox + podman) present? Asked fresh: it may have been installed meanwhile
        win.call("storeback.edition", [], function(r) {
            if (r && r.edition && !win.same(r, win.ed)) win.ed = r
            if (dlg.phase === "ask" && r && r.linux === false) dlg.phase = "need"
        })
    }
    function installSupport() {
        phase = "support"
        if (store.jobs["__linuxsupport__"] === undefined) {
            store.setJob("__linuxsupport__", { frac: 0, text: qsTr("대기 중") })
            installer.install("__linuxsupport__", "repo", "distrobox podman fuse-overlayfs")
        }
    }
    function installFile() {
        phase = "install"; frac = 0; status = qsTr("준비하는 중…")
        win.lxFileBusy = true
        var argv = ["delay-linuxapp", "install-file", file]
        if (!/\.rpm$/i.test(file)) argv.push("debian")
        sys.spawn("lxfile", argv)
    }

    title: phase === "need" ? qsTr("이 파일을 열려면 'Linux 앱 지원'이 필요합니다")
         : phase === "support" ? qsTr("Linux 앱 지원을 설치하는 중입니다")
         : phase === "install" ? qsTr("Linux 앱을 설치하는 중입니다")
         : phase === "done" ? qsTr("설치를 마쳤습니다")
         : phase === "failed" ? qsTr("설치하지 못했습니다")
         : qsTr("이 Linux 앱을 설치할까요?")
    text: phase === "need" ? qsTr("다른 Linux 시스템(Debian, Ubuntu, Fedora)용 앱을 쓰려면 이 기능이 한 번 필요합니다. 설치하면 이어서 이 앱을 설치합니다. 인터넷 연결이 필요합니다.")
        : phase === "done" ? qsTr("설치를 마쳤습니다. 시작 메뉴에서 열 수 있습니다.")
        : phase === "failed" ? err
        : phase === "ask" ? qsTr("처음 설치할 때는 필요한 파일을 내려받느라 몇 분 걸릴 수 있습니다.")
        : ""
    acceptText: phase === "need" ? qsTr("설치 (한 번 클릭)") : phase === "ask" ? qsTr("설치") : qsTr("닫기")
    rejectText: phase === "ask" || phase === "need" ? qsTr("취소") : ""
    onAccepted: {
        if (phase === "ask") { if (win.ed.linux === false) phase = "need"; else installFile() }
        else if (phase === "need") installSupport()
        else close()
    }

    // the file
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 48; radius: Theme.rSm
        color: Theme.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.04)
        SIcon { x: 12; anchors.verticalCenter: parent.verticalCenter; name: "package-x-generic"; size: 22; tint: Theme.text2 }
        SText { x: 44; width: parent.width - 56; anchors.verticalCenter: parent.verticalCenter; text: dlg.fname; font.weight: Font.DemiBold; elide: Text.ElideMiddle }
    }
    // progress
    SText {
        visible: dlg.working
        Layout.fillWidth: true; role: "sub"; font.pixelSize: 12; elide: Text.ElideRight
        text: dlg.phase === "support"
              ? (dlg.supJob && dlg.supJob.frac > 0 ? qsTr("Linux 앱 지원 설치 중 %1%").arg(Math.round(dlg.supJob.frac * 100)) : qsTr("준비하는 중…"))
              : (dlg.frac > 0 ? Math.round(dlg.frac * 100) + "% · " : "") + dlg.status
    }
    SProgress {
        visible: dlg.working
        Layout.fillWidth: true; thickness: 3
        value: dlg.phase === "support" ? (dlg.supJob ? Math.max(0, dlg.supJob.frac) : 0) : dlg.frac
        indeterminate: dlg.phase === "support" ? (!dlg.supJob || dlg.supJob.frac <= 0) : dlg.frac <= 0
    }

    Connections {
        target: installer
        function onFinished(key, ok, msg) {
            if (key !== "__linuxsupport__" || dlg.phase !== "support") return
            win.loadEdition()
            if (ok) dlg.installFile()
            else {
                dlg.err = qsTr("Linux 앱 지원을 설치하지 못했습니다.") + (msg ? " " + msg.substr(0, 160) : "")
                dlg.phase = "failed"
                if (!dlg.visible) dlg.open()
            }
        }
    }
    Connections {
        target: sys
        function onProcLine(id, l) {
            if (id !== "lxfile") return
            var m = l.match(/^@@ (\d+) (.*)$/)
            if (m) { dlg.frac = parseInt(m[1]) / 100; dlg.status = m[2] }
        }
        function onProcDone(id, code) {
            if (id !== "lxfile") return
            win.lxFileBusy = false
            if (code === 0) {
                dlg.phase = "done"
                if (!dlg.visible) toast.show(qsTr("%1 설치를 마쳤습니다. 시작 메뉴에서 열 수 있습니다.").arg(dlg.fname), "g:check")
            } else {
                dlg.err = dlg.status && dlg.frac >= 1 ? dlg.status : qsTr("이 앱을 설치하지 못했습니다.") + (dlg.status ? " " + dlg.status : "")
                dlg.phase = "failed"
                if (!dlg.visible) toast.show(qsTr("%1을(를) 설치하지 못했습니다").arg(dlg.fname), "g:cross")
            }
        }
    }
}
