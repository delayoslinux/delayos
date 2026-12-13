// 하는 일: 셸 명령을 한 번 실행하는 도우미예요. exec() 는 결과를 받고, launch() 는 창 프로그램을 떼어서 띄워요.
// 부르는 곳: StartPanel.qml, CommandBar.qml, ControlCenter.qml, plasmoids/org.delayos.winx/contents/ui/main.qml.
import QtQuick
import org.kde.plasma.plasma5support as P5Support

// Fire-and-forget command runner (no polling; the source is dropped as soon as it finishes).
P5Support.DataSource {
    id: ds
    engine: "executable"
    connectedSources: []
    signal finished(string cmd, int exitCode, string stdout)
    onNewData: (source, data) => {
        disconnectSource(source)
        finished(source, data["exit code"] || 0, data["stdout"] || "")
    }
    // short commands whose output or end is wanted (nmcli, delay-perfmode, qdbus6 ...)
    function exec(cmd) {
        connectSource(cmd)
    }
    // windows (kcmshell6, a terminal): detached, so the source ends at once. A source that stays
    // connected while the window is open makes the engine drop the same command again (second click
    // did nothing until the first window was closed), and the program stayed a child of plasmashell.
    // setsid -f 로 떼어 내야 해요. 연결이 남아 있으면 같은 명령의 두 번째 실행을 엔진이 버려요
    function launch(cmd) {
        connectSource("setsid -f " + cmd + " >/dev/null 2>&1")
    }
    // shell-quote one argument
    function q(s) {
        return "'" + String(s).replace(/'/g, "'\\''") + "'"
    }
}
