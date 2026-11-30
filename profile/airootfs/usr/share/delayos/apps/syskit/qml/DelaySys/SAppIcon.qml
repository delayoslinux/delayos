import QtQuick
import QtQuick.Window
import org.kde.kirigami as Kirigami

// Full-colour app icon: a theme icon name or an absolute file path / URL.
// Both kinds are read and scaled in Qt Quick's image thread (asynchronous Image; theme names through the
// image://icon provider syskit registers), at exactly the size drawn on this screen, so no mipmaps are needed.
// The Store builds dozens of these: before, theme icons were Kirigami.Icon items that rendered their SVG on the
// GUI thread the first time each card scrolled into view (the slow frames of the first scroll). Kirigami.Icon
// is now only made when the provider is missing (an app not started through syskit).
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
    readonly property bool provider: typeof iconProvider !== "undefined" && iconProvider === true
    readonly property string themeName: root.isPath || root.source === "" ? root.fallback : root.source
    readonly property int px: Math.ceil(root.size * (Screen.devicePixelRatio || 1))
    Image {
        id: img
        anchors.fill: parent
        visible: status === Image.Ready
        source: root.isFile ? (root.source.indexOf("/") === 0 ? "file://" + root.source : root.source)
              : root.provider ? "image://icon/" + root.themeName + "?strict" : ""
        sourceSize: Qt.size(root.px, root.px)
        asynchronous: true
        smooth: true
        fillMode: Image.PreserveAspectFit
    }
    Loader {
        anchors.fill: parent
        // also when the provider does not know the name (icons only Kirigami's QIcon lookup finds, e.g. Flatpak exports)
        active: !root.isFile && (!root.provider || img.status === Image.Error)
        sourceComponent: Kirigami.Icon { source: root.themeName; fallback: root.fallback }
    }
}
