// 하는 일: 설치 프로그램 화면들이 같이 쓰는 색·크기 값 모음이에요.
// 부르는 곳: 같은 폴더의 qml 파일들이 DelayStyle { id: ts }로 써요 (설치 프로그램이 떠 있는 동안).
// Shared installer tokens (ui-spec §0.3 / §11). Loaded as a plain QML object by the branding files:
//   DelayStyle { id: ts }
// The installer accent is the system accent blue (#4D6BFE).
import QtQuick

QtObject {
    readonly property color bg: "#1C1C1F"
    readonly property color card: "#2A2A2E"
    readonly property color cardHover: "#323236"
    readonly property color field: "#2D2D31"
    readonly property color fieldBorder: Qt.rgba(1, 1, 1, 0.08)
    readonly property color text1: "#F7F7F8"
    readonly property color text2: "#C2C2C8"
    readonly property color text3: "#8E8E95"
    readonly property color accent: "#4D6BFE"
    readonly property color accentHover: "#6480FF"
    readonly property color accentDim: Qt.rgba(0.30, 0.42, 1.0, 0.45)
    readonly property color accentSoft: Qt.rgba(0.30, 0.42, 1.0, 0.18)
    readonly property color upcoming: "#505056"
    readonly property color track: "#3A3A3F"
    readonly property color tip: "#26262A"
    readonly property color success: "#3FB27F"
    readonly property color ghost: Qt.rgba(1, 1, 1, 0.06)
    readonly property string font: "Inter"
    readonly property string icons: "/usr/share/icons/DelayOS/symbolic/actions/"
}
