// 하는 일: 앱 아이콘을 그려요. 파일 경로면 그대로, 이름이면 아이콘 테마에서 찾아서 보여 줘요.
// 부르는 곳: android, delaystrap, macapps, settings, store, welcome의 QML, DelaySys/SRow.qml.
import QtQuick
import QtQuick.Window
import org.kde.kirigami as Kirigami

// Full-colour app icon: a theme icon name or an absolute file path / URL.
// Both kinds are read and scaled in Qt Quick's image thread (asynchronous Image, a plain file:// URL), at exactly
// the size drawn on this screen, so no mipmaps are needed. Theme names are turned into files by iconResolver
// (apps/common/delayapp.py) in a Python thread of its own; there is no Python image provider any more (a
// provider runs in the image thread and needs the GIL: the Store froze in a deadlock). Kirigami.Icon is only
// made when the theme has no such file (icons only Kirigami's QIcon lookup finds) or there is no resolver.
Item {
    id: root
    property string source: ""
    property int size: 48
    property string fallback: "application-x-executable"
    width: size; height: size
    implicitWidth: size; implicitHeight: size
    readonly property bool isPath: source.indexOf("/") === 0 || source.indexOf("file:") === 0 || source.indexOf("http") === 0
    // a missing local file falls back to the theme icon without a "Cannot open" warning
    readonly property bool isFile: isPath && (source.indexOf("http") === 0 || sys.exists(source))
    readonly property bool resolver: typeof iconResolver !== "undefined" && iconResolver !== null
    readonly property string themeName: root.isPath || root.source === "" ? root.fallback : root.source
    // 주의(성능): 이걸 바꾸면 느려져요 — 아이콘을 찾은 뒤에는 rev를 읽지 않아요. 계속 읽으면 모든 아이콘이 다시 계산돼요.
    // file of the theme icon: "" while it is being looked up, "-" when there is none
    // rev is read only while the answer can still change ("" looking, "-" none yet): a found icon no longer
    // depends on it, so the lookups of other icons (a bump every 30 ms while a Store page fills) do not call
    // Python again for every icon already shown, kept pages included
    readonly property string themeFile: {
        if (!root.resolver || root.isFile) return "-"
        const p = iconResolver.path(root.themeName)
        if (p === "" || p === "-") iconResolver.rev
        return p
    }
    readonly property int px: Math.ceil(root.size * (Screen.devicePixelRatio || 1))
    Image {
        id: img
        anchors.fill: parent
        visible: status === Image.Ready
        source: root.isFile ? (root.source.indexOf("/") === 0 ? "file://" + root.source : root.source)
              : root.themeFile !== "" && root.themeFile !== "-" ? "file://" + root.themeFile : ""
        sourceSize: Qt.size(root.px, root.px)
        asynchronous: true
        smooth: true
        fillMode: Image.PreserveAspectFit
    }
    Loader {
        anchors.fill: parent
        active: !root.isFile && (root.themeFile === "-" || img.status === Image.Error)
        sourceComponent: Kirigami.Icon { source: root.themeName; fallback: root.fallback }
    }
}
