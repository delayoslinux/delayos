import QtQuick
import QtQuick.Window
import DelayUI
import DelaySys

// Home carousel (DelayOS artwork): a diagonal two-colour field from the accent palette with an "orbit" on the
// right, thin rings around a centre with the slide's app icons sitting on them on white tiles. No photographs.
// One slide at a time, cross-fading; moves on by itself every 8 s (not with motion off, not while the pointer
// is on it). Each slide leads somewhere in the Store.
Rectangle {
    id: hero
    property var icons: ({})            // app id -> icon (storeback.home().icons)
    property int cur: 0
    readonly property var slides: [
        { kicker: qsTr("게임"), title: qsTr("오늘 할 게임을 골라 보세요"), sub: qsTr("Steam, Lutris, Bottles로 Linux 게임과 Windows 게임을 한곳에서 시작합니다."),
          apps: ["com.valvesoftware.Steam", "net.lutris.Lutris", "com.usebottles.bottles"], c0: "#4D6BFE", c1: "#6B5BD6", go: "view:games", cta: qsTr("게임 보기") },
        { kicker: qsTr("많이 쓰는 앱"), title: qsTr("전 세계가 쓰는 앱, 클릭 한 번"), sub: qsTr("브라우저, 채팅, 음악 앱을 Flathub와 DelayOS 저장소에서 바로 설치합니다."),
          apps: ["com.google.Chrome", "com.discordapp.Discord", "com.spotify.Client"], c0: "#2D8CD8", c1: "#1E9E9A", go: "cat:popular", cta: qsTr("인기 앱 보기") },
        { kicker: qsTr("사무와 창작"), title: qsTr("문서부터 그림까지"), sub: qsTr("LibreOffice, GIMP, Krita처럼 일과 창작에 쓰는 앱을 모았습니다."),
          apps: ["org.libreoffice.LibreOffice", "org.gimp.GIMP", "org.kde.krita"], c0: "#9A5CD0", c1: "#4D6BFE", go: "cat:Creative", cta: qsTr("둘러보기") },
        { kicker: qsTr("Windows와 Android"), title: qsTr("다른 운영 체제의 앱도"), sub: qsTr("Windows 전용 앱은 딜레이엔진에서, Android 앱은 Waydroid에서 실행합니다."),
          apps: ["id.waydro.waydroid", "com.obsproject.Studio", "org.videolan.VLC"], c0: "#1E9E9A", c1: "#2FA66A", go: "view:windows", cta: qsTr("Windows 앱 보기") }
    ]
    readonly property var slide: slides[cur]
    function go(t) {
        if (t.indexOf("view:") === 0) { search.text = ""; win.go(t.substr(5)) }
        else if (t.indexOf("cat:") === 0) { search.text = ""; win.category = t.substr(4); win.go("browse") }
    }
    function step(d) { cur = (cur + d + slides.length) % slides.length; auto.restart() }
    height: 220
    radius: Theme.rLg
    clip: true
    color: slide.c0

    // not while the window is hidden ("창 닫기" during an install) or minimised: nobody sees the slides then
    Timer { id: auto; interval: 8000; repeat: true; running: hero.visible && win.visible && hero.Window.visibility !== Window.Minimized && hero.Window.visibility !== Window.Hidden && Theme.motion > 0 && !hov.hovered; onTriggered: hero.step(1) }
    HoverHandler { id: hov }

    Repeater {
        model: hero.slides
        Item {
            id: sl
            anchors.fill: parent
            readonly property bool on: index === hero.cur
            opacity: on ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Theme.pageMs * 2; easing.type: Easing.InOutQuad } }
            // diagonal field: a large rotated square carrying the gradient
            Rectangle {
                width: Math.max(hero.width, hero.height) * 1.6; height: width
                anchors.centerIn: parent
                rotation: -24
                gradient: Gradient {
                    GradientStop { position: 0.0; color: Qt.darker(modelData.c0, 1.55) }
                    GradientStop { position: 0.55; color: modelData.c0 }
                    GradientStop { position: 1.0; color: modelData.c1 }
                }
            }
            // orbit: three rings around a point near the right edge
            Item {
                id: orbit
                x: hero.width - 190; y: hero.height / 2
                Repeater {
                    model: [70, 120, 175]
                    Rectangle {
                        x: -modelData; y: -modelData; width: modelData * 2; height: width; radius: modelData
                        color: "transparent"; border.width: 1.5; border.color: Qt.rgba(1, 1, 1, 0.16 - index * 0.03)
                    }
                }
                Rectangle { x: -18; y: -18; width: 36; height: 36; radius: 18; color: Qt.rgba(1, 1, 1, 0.20) }
                // the apps on the rings: [ring radius, angle in degrees, tile size]
                Repeater {
                    model: [[120, -150, 72], [70, 35, 58], [175, 165, 54]]
                    Rectangle {
                        readonly property real ang: modelData[1] * Math.PI / 180
                        width: modelData[2]; height: width; radius: Theme.rMd
                        x: Math.cos(ang) * modelData[0] - width / 2
                        y: Math.sin(ang) * modelData[0] - height / 2
                        color: Qt.rgba(1, 1, 1, 0.94)
                        border.width: 1; border.color: Qt.rgba(1, 1, 1, 0.6)
                        SAppIcon {
                            anchors.centerIn: parent; size: Math.round(parent.width * 0.66)
                            source: hero.icons[sl.modelDataApps[index]] || ""
                            fallback: "application-x-executable"
                        }
                    }
                }
            }
            readonly property var modelDataApps: modelData.apps
            Column {
                x: 32; anchors.verticalCenter: parent.verticalCenter
                width: Math.min(460, hero.width - 420)
                spacing: 8
                SText { text: modelData.kicker; color: Qt.rgba(1, 1, 1, 0.78); font.pixelSize: 12; font.weight: Font.DemiBold; font.letterSpacing: 0.4 }
                SText { width: parent.width; text: modelData.title; color: "white"; font.pixelSize: 26; font.weight: Font.DemiBold; wrapMode: Text.Wrap; elide: Text.ElideNone }
                SText { width: parent.width; text: modelData.sub; color: Qt.rgba(1, 1, 1, 0.86); font.pixelSize: 13; wrapMode: Text.Wrap; elide: Text.ElideNone; lineHeight: 1.2 }
                Item { width: 1; height: 4 }
                Rectangle {
                    width: ctaTxt.implicitWidth + 36; height: 34; radius: 17
                    color: cma.pressed ? Qt.rgba(1, 1, 1, 0.80) : cma.containsMouse ? Qt.rgba(1, 1, 1, 0.98) : Qt.rgba(1, 1, 1, 0.90)
                    SText { id: ctaTxt; anchors.centerIn: parent; text: modelData.cta; color: Qt.darker(modelData.c0, 1.9); font.pixelSize: 13; font.weight: Font.DemiBold }
                    MouseArea { id: cma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; enabled: sl.on
                        activeFocusOnTab: sl.on; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, cma)
                        onClicked: hero.go(modelData.go) }
                }
            }
        }
    }
    // position: short bars at the bottom left, arrows at the bottom right
    Row {
        x: 32; anchors.bottom: parent.bottom; anchors.bottomMargin: 14; spacing: 6
        Repeater {
            model: hero.slides.length
            Rectangle {
                width: index === hero.cur ? 22 : 10; height: 4; radius: 2
                color: Qt.rgba(1, 1, 1, index === hero.cur ? 0.95 : 0.40)
                Behavior on width { NumberAnimation { duration: Theme.fastMs } }
                MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: { hero.cur = index; auto.restart() } }
            }
        }
    }
    Row {
        anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 12; spacing: 6
        Repeater {
            model: [["go-previous", -1], ["go-next", 1]]
            Rectangle {
                width: 30; height: 30; radius: 15
                color: ama.pressed ? Qt.rgba(1, 1, 1, 0.34) : ama.containsMouse ? Qt.rgba(1, 1, 1, 0.26) : Qt.rgba(1, 1, 1, 0.16)
                SIcon { anchors.centerIn: parent; name: modelData[0]; size: 14; tint: "white" }
                MouseArea { id: ama; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: hero.step(modelData[1]) }
            }
        }
    }
}
