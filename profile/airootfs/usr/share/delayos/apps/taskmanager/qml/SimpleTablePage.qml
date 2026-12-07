// 하는 일: 제목 + 프로세스 표만 있는 단순한 페이지 틀이에요. 어떤 칸을 보여 줄지는 부르는 쪽이 columns 로 정해요.
// 부르는 곳: taskmanager/qml/Main.qml (세부 정보, 사용자, 앱 기록 페이지 세 곳).
import QtQuick
import DelayUI

// Page with a title and a ProcTable over backend.rows (세부 정보, 사용자, 앱 기록).
Item {
    id: page
    property string title: ""
    property string subtitle: ""
    property var columns: []

    Column {
        x: 14; y: 12
        Text { text: page.title; font.family: Theme.font; font.pixelSize: 16; font.weight: Font.DemiBold; color: Theme.text1 }
        Text { visible: page.subtitle !== ""; text: page.subtitle; font.family: Theme.font; font.pixelSize: 12; color: Theme.text2 }
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 10; y: 8
        TButton {
            variant: "ghost"; iconName: "ban"; text: qsTr("작업 끝내기"); font.weight: Font.Normal; fontSize: 12
            // 제목 글자로 "세부 정보" 페이지인지 알아내요 (사용자·앱 기록 페이지에는 이 단추가 없어요)
            visible: page.title === qsTr("세부 정보")
            enabled: table.selectedKey !== ""
            onClicked: backend.endTask(table.selectedKey)
        }
    }
    ProcTable {
        id: table
        anchors.fill: parent
        anchors.topMargin: page.subtitle !== "" ? 56 : 44
        model: backend.rows
        columns: page.columns
        sortKey: backend.sortKey()
        onSortRequested: (k) => { backend.sortBy(k); sortKey = backend.sortKey() }
    }
}
