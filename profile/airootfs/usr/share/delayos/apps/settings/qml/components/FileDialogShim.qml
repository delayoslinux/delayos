// 하는 일: 사진 파일을 고르는 창이에요. 고른 파일의 경로를 picked 신호로 알려 줘요.
// 부르는 곳: 설정 페이지 Accounts, AppSupport, Background (qml/pages/).
import QtQuick
import QtCore
import QtQuick.Dialogs

// Native (portal) image picker; emits a local path.
FileDialog {
    signal picked(string path)
    title: qsTr("사진 선택")
    nameFilters: [qsTr("이미지 (*.png *.jpg *.jpeg *.webp *.avif *.jxl *.svg)")]
    currentFolder: StandardPaths.writableLocation(StandardPaths.PicturesLocation)
    onAccepted: picked(decodeURIComponent(selectedFile.toString().replace("file://", "")))
}
