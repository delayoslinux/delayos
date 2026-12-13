// 하는 일: 홈 화면 맨 위의 큰 배너예요 (떠 있는 아이콘 타일과 소개 글). 움직이지 않아요.
// 부르는 곳: store/qml/main.qml (homePage)
import QtQuick
import DelayUI
import DelaySys

// Home banner (the Store's first look, kept): a deep accent gradient, rounded tiles floating on its right third
// (some of them accent tiles with a glyph, the biggest one carrying the DelayOS logo) and four short promises.
// Static: nothing moves while it is on screen. Delay Light draws its top light edge.
Rectangle {
    id: hero
    property bool windows: true        // Windows app support chosen in 앱 지원: else the games line leaves Windows out
    property var icons: ({})            // app id -> icon (storeback.home().icons): a few real apps on the dark tiles
    readonly property var iconApps: ["com.valvesoftware.Steam", "com.discordapp.Discord", "org.libreoffice.LibreOffice", "org.gimp.GIMP",
                                      "org.mozilla.firefox", "com.google.Chrome", "org.telegram.desktop", "com.spotify.Client"]
    height: 232
    radius: Theme.rXl
    clip: true
    gradient: Gradient {
        orientation: Gradient.Horizontal
        GradientStop { position: 0.0; color: Qt.darker(Theme.accent, 7.5) }
        GradientStop { position: 0.55; color: Qt.darker(Theme.accent, 4.6) }
        GradientStop { position: 1.0; color: Qt.darker(Theme.accent, 2.2) }
    }
    SLight { radius: hero.radius; tone: Qt.lighter(Theme.accent, 1.4) }

    // floating tiles: [x, y (parts of the area), size, kind]; kind 1-3 accent with a glyph, 4 the logo,
    // 5-12 a dark tile with an app icon (iconApps). No empty tile: four plain dark ones looked like icons that
    // failed to load (install test, 2026-12-06).
    Item {
        anchors.right: parent.right
        width: parent.width * 0.40; height: parent.height
        Repeater {
            model: [
                [0.05, 0.62, 44, 5], [0.22, 0.30, 40, 9], [0.38, 0.06, 38, 2], [0.40, 0.52, 62, 4], [0.58, 0.24, 42, 6],
                [0.64, 0.70, 40, 3], [0.72, 0.04, 44, 10], [0.80, 0.40, 50, 1], [0.92, 0.16, 40, 7], [0.90, 0.72, 44, 8],
                [0.10, 0.08, 36, 11], [0.28, 0.82, 34, 12]
            ]
            Rectangle {
                readonly property var d: modelData
                readonly property bool lit: d[3] >= 1 && d[3] <= 4
                x: d[0] * parent.width; y: d[1] * parent.height
                width: d[2]; height: d[2]; radius: d[2] * 0.34
                rotation: (index % 3 - 1) * 4
                gradient: Gradient {
                    GradientStop { position: 0; color: lit ? Qt.lighter(Theme.accent, 1.1) : Qt.darker(Theme.accent, 4.2) }
                    GradientStop { position: 1; color: lit ? Qt.darker(Theme.accent, 1.6) : Qt.darker(Theme.accent, 6.5) }
                }
                border.width: 1; border.color: Qt.rgba(1, 1, 1, lit ? 0.25 : 0.07)
                SIcon {
                    visible: d[3] >= 1 && d[3] <= 3
                    anchors.centerIn: parent; size: Math.round(parent.width * 0.45); tint: "white"
                    name: ["", "view-app-grid-symbolic", "media-playback-start", "g:gamepad"][d[3]] || ""
                }
                SIcon {
                    visible: d[3] === 4
                    anchors.centerIn: parent; size: Math.round(parent.width * 0.62); tint: "white"
                    name: "delayos-logo-symbolic"
                }
                SAppIcon {
                    visible: d[3] >= 5
                    anchors.centerIn: parent; size: Math.round(parent.width * 0.58)
                    source: d[3] >= 5 ? (hero.icons[hero.iconApps[d[3] - 5]] || "") : ""
                    fallback: "application-x-executable"
                }
            }
        }
    }
    Column {
        x: 28; y: 26
        width: parent.width * 0.60 - 28
        spacing: 6
        SText { text: qsTr("딜레이스토어"); color: Qt.lighter(Theme.accent, 1.35); font.pixelSize: 12; font.weight: Font.DemiBold }
        SText { width: parent.width; text: qsTr("필요한 모든 일을 위한 앱"); color: "white"; font.pixelSize: 28; font.weight: Font.DemiBold }
        SText { width: parent.width; text: qsTr("Flathub, DelayOS 저장소, 제작사가 제공하는 앱을 한곳에서 설치하고 업데이트하세요."); color: "#B9BFD2"; font.pixelSize: 13; wrapMode: Text.Wrap; elide: Text.ElideNone; maximumLineCount: 2 }
        Item { width: 1; height: 10 }
        Grid {
            columns: 2; columnSpacing: 36; rowSpacing: 12
            Repeater {
                model: [["g:shield", qsTr("믿을 수 있는 출처"), qsTr("Flathub와 제작사 공식 파일")], ["view-refresh", qsTr("한곳에서 업데이트"), qsTr("한 번에 모두 업데이트")],
                        ["g:check", qsTr("클릭 한 번"), qsTr("설치 파일을 찾을 필요 없음")], windows ? ["g:gamepad", qsTr("게임과 Windows 앱도"), qsTr("Steam부터 딜레이엔진까지")] : ["g:gamepad", qsTr("게임"), qsTr("PC 게임과 실행 방식")]]
                Row {
                    spacing: 9
                    Rectangle {
                        width: 28; height: 28; radius: 14; anchors.verticalCenter: parent.verticalCenter
                        color: Qt.rgba(1, 1, 1, 0.08)
                        SIcon { anchors.centerIn: parent; name: modelData[0]; size: 14; tint: Qt.lighter(Theme.accent, 1.35) }
                    }
                    Column {
                        SText { text: modelData[1]; color: "white"; font.pixelSize: 13; font.weight: Font.DemiBold }
                        SText { text: modelData[2]; color: "#AEB5C9"; font.pixelSize: 12 }
                    }
                }
            }
        }
    }
}
