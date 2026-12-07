// 하는 일: 키보드 단축키 페이지예요. DelayOS의 단축키를 읽기만 하는 목록으로 보여 줘요 (여기서 바꾸지는 않아요).
// 부르는 곳: settings/qml/main.qml이 registry.js의 file: "Shortcuts"를 보고 pages/Shortcuts.qml을 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// 시간 및 언어 › 키보드 단축키: the Windows 11 keys of DelayOS (Win = the Windows/Meta key), read-only list.
// Where each key is set: /etc/skel/.config/kglobalshortcutsrc (header) and docs/en/keyboard-shortcuts.md.
SPage {
    id: pg
    function refresh() {}

    component KeyRow: SRow {
        property string keys: ""
        SText { text: keys; role: "sub"; font.pixelSize: 13 }
    }

    SRow {
        icon: "input-keyboard"; title: qsTr("Windows와 같은 단축키")
        subtitle: qsTr("Win은 키보드의 Windows 키입니다. 단축키는 KDE 단축키 설정에서 바꾸거나 끌 수 있습니다.")
    }

    SHeader { text: qsTr("기본") }
    KeyRow { title: qsTr("시작 메뉴"); keys: "Win" }
    KeyRow { title: qsTr("검색"); keys: "Win+S, Win+Q" }
    KeyRow { title: qsTr("실행 (명령 입력)"); keys: "Win+R" }
    KeyRow { title: qsTr("설정"); keys: "Win+I" }
    KeyRow { title: qsTr("파일 탐색기"); keys: "Win+E" }
    KeyRow { title: qsTr("빠른 설정 (제어 센터)"); keys: "Win+A" }
    KeyRow { title: qsTr("알림"); keys: "Win+N" }
    KeyRow { title: qsTr("빠른 링크 메뉴"); keys: "Win+X" }
    KeyRow { title: qsTr("클립보드 기록"); keys: "Win+V" }
    KeyRow { title: qsTr("이모지"); keys: "Win+. , Win+;" }
    KeyRow { title: qsTr("작업 표시줄의 앱 열기 또는 전환"); keys: "Win+1 ~ Win+9" }
    KeyRow { title: qsTr("작업 관리자"); keys: "Ctrl+Shift+Esc" }
    KeyRow { title: qsTr("터미널"); keys: "Ctrl+Alt+T" }
    KeyRow { title: qsTr("PC 잠금"); keys: "Win+L" }
    KeyRow { title: qsTr("잠금, 로그아웃, 다시 시작, 시스템 종료"); keys: "Ctrl+Alt+Del" }
    KeyRow { title: qsTr("디스플레이 모드 (복제, 확장)"); keys: "Win+P" }

    SHeader { text: qsTr("창") }
    KeyRow { title: qsTr("작업 보기"); keys: "Win+Tab" }
    KeyRow { title: qsTr("창 전환"); keys: "Alt+Tab, Alt+Shift+Tab" }
    KeyRow { title: qsTr("창 닫기"); keys: "Alt+F4" }
    KeyRow { title: qsTr("화면 왼쪽 또는 오른쪽에 맞추기"); keys: "Win+← / →" }
    KeyRow { title: qsTr("최대화"); keys: "Win+↑" }
    KeyRow { title: qsTr("복원, 다시 누르면 최소화"); keys: "Win+↓" }
    KeyRow { title: qsTr("다른 모니터로 옮기기"); keys: "Win+Shift+← / →" }
    KeyRow { title: qsTr("모든 창 최소화, 다시 열기"); keys: "Win+M, Win+Shift+M" }
    KeyRow { title: qsTr("다른 창 모두 최소화"); keys: "Win+Home" }
    KeyRow { title: qsTr("바탕 화면 보기"); keys: "Win+D" }
    KeyRow { title: qsTr("창 배치 레이아웃 편집"); keys: "Win+Z" }
    KeyRow { title: qsTr("항상 위에 표시"); keys: "Win+Ctrl+T" }
    KeyRow { title: qsTr("돋보기 확대, 축소, 끄기"); keys: "Win++, Win+-, Win+Esc" }

    SHeader { text: qsTr("가상 데스크톱") }
    KeyRow { title: qsTr("새 데스크톱"); keys: "Win+Ctrl+D" }
    KeyRow { title: qsTr("현재 데스크톱 닫기"); keys: "Win+Ctrl+F4" }
    KeyRow { title: qsTr("데스크톱 전환"); keys: "Win+Ctrl+← / →" }

    SHeader { text: qsTr("캡처와 입력") }
    KeyRow { title: qsTr("화면 캡처"); keys: "Win+Shift+S, PrtScn" }
    KeyRow { title: qsTr("전체 화면을 사진 › 스크린샷에 저장"); keys: "Win+PrtScn" }
    KeyRow { title: qsTr("한/영 전환"); keys: qsTr("한/영, 오른쪽 Alt, Win+Space, Ctrl+Space") }

    SHeader { text: qsTr("게임") }
    KeyRow { title: qsTr("게임 모드 켜기 또는 끄기"); subtitle: qsTr("Android 게임 중에는 게임 컨트롤을 켜거나 끕니다"); keys: "Win+G" }
    KeyRow { title: qsTr("게임 컨트롤 편집"); keys: "Win+Shift+G" }
    KeyRow { title: qsTr("게임 컨트롤 켜기 또는 끄기 (Android 실행 중)"); keys: "F12" }

    SRow {
        key: "k-change"; icon: "configure-shortcuts"; title: qsTr("단축키 바꾸기"); subtitle: qsTr("KDE 단축키 설정에서 키를 바꾸거나 끕니다")
        chevron: true; onClicked: sys.detach(["kcmshell6", "kcm_keys"])
    }
}
