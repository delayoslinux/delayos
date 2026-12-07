// 하는 일: 설정 › 앱 페이지예요. 설치된 앱, 기본 앱, 시작 프로그램 같은 아래 페이지로 가는 목록이에요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 apps 항목(file: "Apps")을 보고 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// 앱
SPage {
    id: pg
    SRow { icon: "view-list-icons"; title: qsTr("설치된 앱"); subtitle: qsTr("앱 제거, 크기 및 출처 확인"); chevron: true; onClicked: pg.navigate("installed") }
    SRow { icon: "starred-symbolic"; title: qsTr("기본 앱"); subtitle: qsTr("웹 브라우저 및 파일 형식별 기본 앱"); chevron: true; onClicked: pg.navigate("defaultapps") }
    SRow { icon: "system-run"; title: qsTr("시작 프로그램"); subtitle: qsTr("로그인할 때 자동으로 시작되는 앱"); chevron: true; onClicked: pg.navigate("startup") }
    SRow { icon: "input-keyboard"; title: qsTr("키 매핑"); subtitle: qsTr("키보드와 마우스로 Android 게임 플레이"); chevron: true; onClicked: pg.navigate("keymapping") }
    SHeader { text: qsTr("앱 더 받기") }
    SRow { appIcon: "delayos-store"; title: qsTr("딜레이스토어"); subtitle: qsTr("Flathub와 공식 저장소의 앱을 찾아 설치합니다"); chevron: true; onClicked: sys.detach(["delay-store"]) }
    SRow { icon: "window-duplicate"; title: qsTr("앱 호환성"); subtitle: qsTr("Windows 프로그램, Android 앱 실행"); chevron: true; onClicked: pg.navigate("appsupport") }
}
