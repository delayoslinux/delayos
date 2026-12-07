// 하는 일: 설정 › 시스템 › 정보 페이지예요. PC 이름, 프로세서, 메모리, DelayOS 버전을 보여 줘요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 about 항목(file: "About")을 보고 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// 시스템 › 정보 (real hardware info)
SPage {
    id: pg
    property var i: ({})
    function refresh() { win.call("sb.system.summary", [], function(r) { if (r && !r.error) pg.i = r }) }
    function copyAll() {
        var t = qsTr("장치 이름: ") + pg.i.hostname + qsTr("\n모델: ") + pg.i.model + qsTr("\n프로세서: ") + pg.i.cpu + " (" + pg.i.cores + qsTr("스레드)\n메모리: ") + pg.i.ram +
                qsTr("\n그래픽: ") + (pg.i.gpus || []).join(", ") + qsTr("\n저장소: ") + pg.i.disk + qsTr("\n운영 체제: ") + pg.i.os + qsTr("\n커널: ") + pg.i.kernel + "\nPlasma: " + pg.i.plasma
        clip.text = t; clip.selectAll(); clip.copy()
        win.toast(qsTr("클립보드에 복사했습니다"))
    }
    TextEdit { id: clip; visible: false }

    RowLayout {
        Layout.fillWidth: true; Layout.bottomMargin: 10; spacing: 16
        Image { source: "file:///usr/share/delayos/logo/delayos.svg"; sourceSize: Qt.size(96, 96); Layout.preferredWidth: 48; Layout.preferredHeight: 48; visible: status === Image.Ready }
        ColumnLayout { spacing: 2
            SText { text: pg.i.hostname || ""; font.pixelSize: 20; font.weight: Font.DemiBold }
            SText { text: pg.i.model || ""; role: "sub"; font.pixelSize: 13 } }
        Item { Layout.fillWidth: true }
        SButton { text: qsTr("이름 바꾸기"); onClicked: pg.navigate("system#rename") }
    }

    component InfoLine: RowLayout {
        property string k; property string v
        Layout.fillWidth: true; Layout.leftMargin: 48; spacing: 12
        SText { text: k; role: "sub"; font.pixelSize: 13; Layout.preferredWidth: 140 }
        SText { text: v; font.pixelSize: 13; Layout.fillWidth: true; wrapMode: Text.Wrap; elide: Text.ElideNone }
    }

    SExpander {
        icon: "computer"; title: qsTr("장치 사양"); subtitle: ""
        trailing: SButton { text: qsTr("복사"); onClicked: pg.copyAll() }
        InfoLine { k: qsTr("장치 이름"); v: pg.i.hostname || "" }
        InfoLine { k: qsTr("프로세서"); v: (pg.i.cpu || "") + (pg.i.cores ? "  ·  " + qsTr("%1스레드").arg(pg.i.cores) : "") }
        InfoLine { k: qsTr("설치된 RAM"); v: pg.i.ram || "" }
        InfoLine { k: qsTr("그래픽"); v: (pg.i.gpus || []).join("\n") }
        InfoLine { k: qsTr("저장소"); v: pg.i.disk ? pg.i.disk + " (" + pg.i.diskUsed + qsTr(" 사용 중)") : "" }
        InfoLine { k: qsTr("시스템 종류"); v: (pg.i.arch === "x86_64" ? qsTr("64비트 운영 체제, x64 기반 프로세서") : pg.i.arch || "") }
        InfoLine { k: qsTr("보안 부팅"); v: pg.i.secureBoot || "" }
    }
    Item { height: 4; Layout.fillWidth: true }
    SExpander {
        icon: "help-about"; title: qsTr("DelayOS 사양")
        InfoLine { k: qsTr("에디션"); v: pg.i.os || "DelayOS" }
        InfoLine { k: qsTr("버전"); v: pg.i.osVersion || "" }
        InfoLine { k: qsTr("커널"); v: pg.i.kernel || "" }
        InfoLine { k: qsTr("데스크톱"); v: "KDE Plasma " + (pg.i.plasma || "") + " · Wayland" }
        InfoLine { k: "Qt"; v: pg.i.qt || "" }
        InfoLine { k: qsTr("가동 시간"); v: pg.i.uptime || "" }
    }
    SHeader { text: qsTr("관련 설정") }
    SRow { icon: "view-refresh"; title: qsTr("업데이트 및 드라이버"); chevron: true; onClicked: pg.navigate("update") }
    SRow { icon: "computer"; title: qsTr("자세한 하드웨어 정보"); subtitle: qsTr("PCI, USB, 메모리 및 센서"); chevron: true; onClicked: sys.detach(["kinfocenter"]) }
}
