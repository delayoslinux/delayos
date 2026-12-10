// 하는 일: 작업 관리자의 설정 페이지예요. 처음 열리는 페이지와 새로 고침 속도를 골라요.
// 부르는 곳: taskmanager/qml/Main.qml (Component settingsPage → pageLoader).
import QtQuick
import DelayUI

// 설정: default start page and live update speed.
Flickable {
    contentHeight: col.height + 32
    clip: true
    Column {
        id: col
        x: 20; y: 14
        width: parent.width - 40
        spacing: 4
        Text { text: qsTr("설정"); font.family: Theme.font; font.pixelSize: 16; font.weight: Font.DemiBold; color: Theme.text1; bottomPadding: 8 }
        TRow {
            iconName: "home"; title: qsTr("기본 시작 페이지"); subtitle: qsTr("작업 관리자를 열 때 처음 보이는 페이지")
            TDropdown {
                readonly property var keys: ["processes", "performance", "apphistory", "startup", "users", "details", "services"]
                model: [qsTr("프로세스"), qsTr("성능"), qsTr("앱 기록"), qsTr("시작 앱"), qsTr("사용자"), qsTr("세부 정보"), qsTr("서비스")]
                currentIndex: Math.max(0, keys.indexOf(backend.getStartPage()))
                onActivated: (i) => backend.setStartPage(keys[i])
            }
        }
        TRow {
            iconName: "refresh"; title: qsTr("실시간 업데이트 속도"); subtitle: qsTr("창이 보일 때만 새로 고쳐요")
            TDropdown {
                readonly property var vals: [500, 1000, 4000, 0]
                model: [qsTr("높음"), qsTr("보통"), qsTr("낮음"), qsTr("일시 중지")]
                currentIndex: Math.max(0, vals.indexOf(backend.interval === 2000 ? 1000 : backend.interval))     // 2 s: the weak PC's "보통"
                onActivated: (i) => backend.interval = vals[i]
            }
        }
    }
}
