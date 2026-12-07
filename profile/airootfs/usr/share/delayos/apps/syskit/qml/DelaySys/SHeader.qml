// 하는 일: 페이지 맨 위의 제목 줄이에요.
// 부르는 곳: android, delaystrap, drivers의 QML. 설정 페이지는 settings/qml/controls/의 같은 이름 파일을 대신 써요.
import QtQuick
import QtQuick.Layouts
import DelayUI

// Section header: 13 px Semibold, 16 px above its group.
SText {
    role: "header"
    Layout.fillWidth: true
    Layout.topMargin: 16
    Layout.bottomMargin: 4
}
