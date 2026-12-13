// 하는 일: 설치 USB(라이브)로 켰을 때 뜨는 첫 창이에요 — [DelayOS 설치] 또는 [먼저 체험하기].
// 부르는 곳: /usr/bin/delay-welcome --live (라이브 첫 로그인 때 /usr/lib/delayos/delay-welcome-session 이 실행).
import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import DelayUI
import DelaySys

// Live medium welcome (delay-welcome --live): opened once at the first login of the live session by
// delay-welcome-session, like the first screen of Windows Setup. Two big choices:
//   DelayOS 설치   -> /usr/lib/delayos/delay-install-start (the same as the "Install DelayOS" desktop icon), window closes
//   먼저 체험하기   -> window closes; the desktop icon stays for later
Window {
    id: win
    width: Math.min(820, Screen.desktopAvailableWidth - 40)
    height: Math.min(560, Screen.desktopAvailableHeight - 40)
    minimumWidth: 640; minimumHeight: 480
    visible: true
    title: qsTr("DelayOS 설치")
    color: Theme.dark ? "#1C1C1F" : "#F3F3F5"

    // A Korean screen needs no hint about the Korean boot entry; every other language gets it (in Korean, for
    // the people who need it).
    readonly property bool korean: Qt.uiLanguage.indexOf("ko") === 0 || Qt.locale().name.indexOf("ko") === 0
    property bool starting: false

    Component.onCompleted: { var _ac = sys.accent(); if (_ac) Theme.accent = _ac; Theme.dark = sys.dark() }

    function install() {
        // 두 번 눌러도 설치 프로그램이 두 개 뜨지 않게 막아요
        if (starting) return
        starting = true
        sys.detach(["/usr/lib/delayos/delay-install-start"])
        quitLater.start()          // the installer asks for nothing first: the window gives way to it
    }
    Timer { id: quitLater; interval: 600; onTriggered: Qt.quit() }

    ColumnLayout {
        id: col
        anchors.centerIn: parent
        anchors.verticalCenterOffset: -10
        width: Math.min(parent.width - 64, 680)
        spacing: 12
        TPageIn { target: col }

        Image {
            Layout.alignment: Qt.AlignHCenter
            source: "file:///usr/share/delayos/logo/delayos.svg"
            sourceSize: Qt.size(144, 144)
            Layout.preferredWidth: 72; Layout.preferredHeight: 72
        }
        SText { Layout.alignment: Qt.AlignHCenter; text: qsTr("DelayOS에 오신 것을 환영합니다"); font.pixelSize: 28; font.weight: Font.DemiBold }
        SText {
            Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; role: "sub"; font.pixelSize: 14
            text: qsTr("이 PC에 DelayOS를 설치하거나, 아무것도 바꾸지 않고 먼저 체험해 보세요.")
        }
        Item { width: 1; height: 10 }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 16
            Repeater {
                model: [
                    { key: "install", title: qsTr("DelayOS 설치"), icon: "delayos-installer", fallback: "system-software-install",
                      desc: qsTr("이 PC에 설치합니다. 다음 화면에서 설치할 위치를 고릅니다.") },
                    { key: "try", title: qsTr("먼저 체험하기"), icon: "", fallback: "",
                      desc: qsTr("설치하지 않고 USB에서 그대로 써 봅니다. 나중에 바탕 화면의 'DelayOS 설치' 아이콘으로 설치할 수 있습니다.") }
                ]
                Rectangle {
                    id: tile
                    readonly property bool primary: modelData.key === "install"
                    Layout.preferredWidth: 312; Layout.preferredHeight: 176
                    radius: Theme.rMd
                    color: primary ? (tma.containsMouse ? Qt.lighter(Theme.accent, 1.06) : Theme.accent)
                                   : (tma.containsMouse ? Theme.cardHover : Theme.card)
                    border.width: primary ? 0 : 1; border.color: Theme.rim
                    opacity: win.starting && !primary ? 0.5 : 1
                    ColumnLayout {
                        anchors.fill: parent; anchors.margins: 22; spacing: 8
                        Item {
                            Layout.preferredWidth: 40; Layout.preferredHeight: 40
                            SAppIcon { visible: tile.primary; size: 40; source: modelData.icon; fallback: modelData.fallback }
                            STile { visible: !tile.primary; icon: "g:cursor"; glyph: Theme.accent; size: 40 }
                        }
                        SText {
                            text: modelData.title; font.pixelSize: 18; font.weight: Font.DemiBold
                            color: tile.primary ? Theme.textOnAccent : Theme.text1
                        }
                        SText {
                            Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 13; lineHeight: 1.2
                            text: tile.primary && win.starting ? qsTr("설치 프로그램을 여는 중…") : modelData.desc
                            color: tile.primary ? Theme.textOnAccent : Theme.text2
                            opacity: tile.primary ? 0.9 : 1
                        }
                        Item { Layout.fillHeight: true }
                    }
                    MouseArea {
                        id: tma
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        activeFocusOnTab: true
                        onActiveFocusChanged: Theme.focusRing(parent, activeFocus)
                        Keys.onPressed: (e) => Theme.keyClick(e, tma)
                        onClicked: { if (tile.primary) win.install(); else Qt.quit() }
                    }
                }
            }
        }

        Item { width: 1; height: 8 }
        SText {
            Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; role: "sub"; font.pixelSize: 12
            color: Theme.text3
            text: qsTr("DelayOS의 언어는 설치할 때 '지역' 단계에서 고를 수 있습니다. 설치하기 전에는 PC의 파일이 바뀌지 않습니다.")
        }
        SText {
            visible: !win.korean
            Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; font.pixelSize: 12
            color: Theme.text3
            // deliberately not translated: meant for people who read Korean
            // boot menu entry names: build.sh (syslinux, systemd-boot), tools/iso-secureboot/grub.cfg; on the
            // Korean ISO the English session comes from its second entry and the first one is Korean
            text: "한국어로 쓰려면 PC를 다시 시작한 뒤 부팅 메뉴에서 \"Start DelayOS in Korean\"을 고르세요(한국어판 ISO는 첫 항목)."
        }
    }
}
