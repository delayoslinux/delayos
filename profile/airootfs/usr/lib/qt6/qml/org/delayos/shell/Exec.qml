// 하는 일: 셸 명령을 한 번 실행하고 결과(출력, 종료 코드)를 알려 주는 도우미예요.
// 부르는 곳: Activator.qml, BarContextArea.qml, 독(dock/main.qml, DockMenu.qml), desktopmenu/DesktopMenu.qml.
import QtQuick
import org.kde.plasma.plasma5support as P5Support

// Fire-and-forget / one-shot shell command runner for shell plasmoids.
//   Exec { id: sh; onFinished: (cmd, out, code) => ... }   sh.run("delay-gamemode status")
P5Support.DataSource {
    id: src
    engine: "executable"
    connectedSources: []
    signal finished(string cmd, string stdout, int exitCode)
    property int _seq: 0
    onNewData: (source, data) => {
        disconnectSource(source)
        // strip the uniquifying comment again
        var cmd = source.replace(/ #\d+$/, "")
        src.finished(cmd, data["stdout"] || "", data["exit code"] || 0)
    }
    function run(cmd) {
        // 같은 명령은 엔진이 한 번만 실행해서, 끝에 번호 주석(#n)을 붙여 매번 다른 명령처럼 만들어요
        _seq = (_seq + 1) % 100000
        connectSource(cmd + " #" + _seq)
    }
}
