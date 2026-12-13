// 하는 일: 파일·폴더 아이콘 하나를 그려요. 폴더 그림, 사진 미리보기, 또는 파일 종류에 맞는 아이콘.
// 부르는 곳: files/qml/FolderView.qml, HomePage.qml, DetailsPane.qml, QuickLook.qml.
import QtQuick
import DelayUI

// File/folder icon: pink folder (optional white glyph), image thumbnail, or the theme icon for the MIME type.
Item {
    id: fi
    property string path: ""
    property string icon: ""
    property bool isDir: false
    property bool isImage: false
    property string glyph: ""          // white glyph on a folder (Quick access cards)
    property int size: 48
    width: size
    height: size

    Image {
        id: folderImg
        visible: fi.isDir
        anchors.fill: parent
        source: fi.isDir ? Qt.resolvedUrl("folder.svg") : ""
        sourceSize: Qt.size(fi.size * 2, fi.size * 2)
    }
    // 주의(성능): 이걸 바꾸면 느려져요 — 폴더 위의 흰 그림은 쓰는 곳(홈의 빠른 액세스 카드)에서만 만들어요. 늘 만들면 폴더를 열 때 타일마다 안 보이는 아이콘(Shape)을 하나씩 더 만들어요
    // The glyph is a TIcon (an Item, a Shape, its path and the lookup of the icon). Only the seven quick
    // access cards of the home page have one; every tile and row of a folder built it too and hid it.
    // Loaded only where there is a glyph, at the same place and size (expected: 3-5 ms less per 100 tiles).
    Loader {
        active: fi.isDir && fi.glyph !== ""
        anchors.centerIn: parent
        anchors.verticalCenterOffset: fi.size * 0.09
        sourceComponent: TIcon {
            name: fi.glyph
            size: Math.round(fi.size * 0.36)
            stroke: 1.8
            color: "white"
        }
    }
    // A thumbnail that has to be loaded fades in over the type icon (opacity only, swapMs); one that was
    // already in the cache (Ready at once, e.g. scrolling back) is shown without motion.
    Image {
        id: thumb
        visible: !fi.isDir && fi.isImage && status === Image.Ready
        property bool waited: false
        onStatusChanged: {
            if (status === Image.Loading) { waited = true; return }
            if (status === Image.Ready && waited && Theme.motion > 0) { opacity = 0; fadeIn.restart() } else opacity = 1
            waited = false
        }
        NumberAnimation on opacity { id: fadeIn; running: false; to: 1; duration: Theme.swapMs; easing.type: Easing.OutCubic }
        anchors.centerIn: parent
        width: Math.min(fi.size, implicitWidth); height: Math.min(fi.size * 0.8, implicitHeight)
        fillMode: Image.PreserveAspectFit
        // 주의(성능): 이걸 바꾸면 느려져요 — 타일마다 불리는 줄이에요. thumbs.url() 은 기억해 둔 답만 주고, thumbs.rev 가 바뀌면 다시 물어봐요
        // file:// of the cached thumbnail (made by Python threads; no image provider: deadlock)
        source: !fi.isDir && fi.isImage ? (thumbs.rev, thumbs.url(fi.path, fi.size > 96)) : ""
        sourceSize: Qt.size(fi.size > 96 ? 256 : 128, fi.size > 96 ? 256 : 128)
        // 주의(성능): 이걸 바꾸면 느려져요 — asynchronous 는 그림을 다른 스레드에서 읽어요. 끄면 스크롤할 때 그림 읽느라 화면이 끊겨요
        asynchronous: true
        cache: true
        Rectangle { anchors.fill: parent; color: "transparent"; border.width: 1; border.color: Qt.rgba(1, 1, 1, 0.12); radius: 2 }
    }
    Image {
        // the type icon stays under a thumbnail that is still fading in
        visible: !fi.isDir && (!thumb.visible || thumb.opacity < 1)
        opacity: thumb.visible ? 1 - thumb.opacity : 1
        anchors.fill: parent
        source: !fi.isDir && fi.icon !== "" ? (iconResolver.rev, iconResolver.url(fi.icon)) : ""
        sourceSize: Qt.size(fi.size * 2, fi.size * 2)
        asynchronous: true
    }
}
