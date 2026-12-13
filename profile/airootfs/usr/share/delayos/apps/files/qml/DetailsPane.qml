// 하는 일: 오른쪽 "세부 정보" 창이에요 (Alt+P). 고른 항목의 미리보기, 이름, 종류, 크기, 날짜와 몇 가지 단추를 보여 줘요.
// 부르는 곳: files/qml/Main.qml 의 Loader detailsPane (세부 정보 창을 처음 켤 때 만들어요).
import QtQuick
import QtQuick.Templates as T
import DelayUI

// Details pane (Alt+P, 300 px): preview (folder icon / image / monospace first lines), name, kind,
// action icons (open, share, rename, copy, delete, more), key/value list.
Rectangle {
    id: dp
    property string path: ""
    // picked: path is a selected item (false: the open folder itself is shown). Rename and 휴지통으로 이동 act only on
    // a picked item, never on the folder you are in, and not inside the trash (items there are renamed/trashed
    // only through 복원 / 영구 삭제, or their .trashinfo link breaks)
    property bool picked: false
    property bool inTrash: false
    // 주의(성능): 이걸 바꾸면 느려져요 — 창이 보일 때만 backend.info() 를 불러요. 바인딩으로 바꾸면 창이 숨어 있어도 고를 때마다 폴더·파일을 읽어요
    // Read only while the pane is shown. It was a binding (backend.info() at every selection change, with a
    // directory listing for a folder and a read of a text file, while the pane is hidden, its default), and
    // refresh() assigned to it, which removed the binding: after the first listing the pane stopped
    // following the selection.
    property var info: null
    signal openRequested(string path)
    signal renameRequested(string path)
    signal moreRequested()
    color: Theme.windowBg
    function refresh() { info = visible && path ? backend.info(path) : null }
    onPathChanged: refresh()
    onVisibleChanged: refresh()
    Component.onCompleted: refresh()
    Connections { target: backend; function onListingChanged() { if (dp.visible) dp.refresh() } }

    Rectangle { width: 1; height: parent.height; color: Theme.divider }

    Flickable {
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: 12
        contentHeight: col.height + 24
        clip: true
        T.ScrollBar.vertical: TScrollBar {}
        Column {
            id: col
            y: 12
            width: parent.width
            spacing: 0
            visible: !!dp.info
            Rectangle {
                width: parent.width
                height: 150
                radius: Theme.rMd
                color: dp.info && dp.info.isText ? Theme.dark ? "#0A0C11" : "#FFFFFF" : Theme.card
                border.width: 1
                border.color: Theme.divider
                clip: true
                FileIcon {
                    visible: !!dp.info && !dp.info.isText && !dp.info.isImage
                    anchors.centerIn: parent
                    size: 72
                    path: dp.path; icon: dp.info ? dp.info.icon : ""; isDir: !!dp.info && dp.info.isDir
                }
                Image {
                    visible: !!dp.info && dp.info.isImage
                    anchors.fill: parent; anchors.margins: 6
                    fillMode: Image.PreserveAspectFit
                    source: dp.info && dp.info.isImage ? (thumbs.rev, thumbs.url(dp.path, true)) : ""
                    sourceSize: Qt.size(256, 256)
                    asynchronous: true
                }
                Text {
                    visible: !!dp.info && dp.info.isText
                    anchors.fill: parent; anchors.margins: 10
                    text: dp.info ? dp.info.preview : ""
                    textFormat: Text.PlainText
                    font.family: Theme.mono; font.pixelSize: 10
                    color: Theme.text2
                    wrapMode: Text.WrapAnywhere
                    clip: true
                    lineHeight: 1.25
                }
            }
            Item { width: 1; height: 12 }
            Text { width: parent.width; text: dp.info ? dp.info.name : ""; font.family: Theme.font; font.pixelSize: 16; font.weight: Font.DemiBold; color: Theme.text1; wrapMode: Text.WrapAnywhere; maximumLineCount: 3 }
            Text { text: dp.info ? (dp.info.isDir ? qsTr("폴더") : dp.info.kind) : ""; font.family: Theme.font; font.pixelSize: 12; color: Theme.text2; topPadding: 2 }
            Item { width: 1; height: 10 }
            Row {
                spacing: 6
                TIconButton { iconName: "folder-open"; tip: qsTr("열기"); onClicked: dp.openRequested(dp.path) }
                TIconButton { iconName: "share"; tip: qsTr("경로 복사"); onClicked: { backend.copyText(dp.path); win.toast.show(qsTr("경로를 복사했어요"), "check") } }
                TIconButton { iconName: "rename"; tip: qsTr("이름 바꾸기"); enabled: dp.picked && !dp.inTrash; onClicked: dp.renameRequested(dp.path) }
                TIconButton { iconName: "copy"; tip: qsTr("복사"); onClicked: backend.setClipboard([dp.path], false) }
                TIconButton { iconName: "trash"; tip: qsTr("휴지통으로 이동"); enabled: dp.picked && !dp.inTrash; onClicked: backend.trash([dp.path]) }
                TIconButton { iconName: "info"; tip: qsTr("속성"); onClicked: dp.moreRequested() }
            }
            Item { width: 1; height: 8 }
            Rectangle { width: parent.width; height: 1; color: Theme.divider }
            Item { width: 1; height: 10 }
            Repeater {
                model: !dp.info ? [] : dp.info.isDir
                    ? [[qsTr("포함"), dp.info.contains], [qsTr("수정한 날짜"), dp.info.modified], [qsTr("만든 날짜"), dp.info.created], [qsTr("위치"), dp.info.where]]
                    : [[qsTr("크기"), dp.info.size], [qsTr("수정한 날짜"), dp.info.modified], [qsTr("만든 날짜"), dp.info.created], [qsTr("연 날짜"), dp.info.opened], [qsTr("위치"), dp.info.where]]
                delegate: Column {
                    required property var modelData
                    width: col.width
                    bottomPadding: 8
                    Text { text: modelData[0]; font.family: Theme.font; font.pixelSize: 11; color: Theme.text2 }
                    Text { width: parent.width; text: modelData[1] || "—"; font.family: Theme.font; font.pixelSize: 12; color: Theme.text1; wrapMode: Text.WrapAnywhere }
                }
            }
        }
        Column {
            visible: !dp.info
            y: 60
            width: parent.width
            spacing: 8
            TIcon { anchors.horizontalCenter: parent.horizontalCenter; name: "panel-right"; size: 40; stroke: 1.2; color: Theme.text3 }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: qsTr("항목을 선택하면 세부 정보가 표시돼요"); font.family: Theme.font; font.pixelSize: 12; color: Theme.text2 }
        }
    }
}
