// 하는 일: TMenu 안의 구분선이에요.
// 부르는 곳: `import DelayUI` 로 써요. 파일, 메모장, 작업 관리자 앱.
import QtQuick
import QtQuick.Templates as T
import DelayUI

T.MenuSeparator {
    implicitHeight: 9
    topPadding: 4
    bottomPadding: 4
    leftPadding: 6
    rightPadding: 6
    contentItem: Rectangle { implicitHeight: 1; color: Theme.divider }
}
