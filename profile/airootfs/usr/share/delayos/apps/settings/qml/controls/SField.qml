// 하는 일: 설정 앱 전용 글자 입력 칸이에요. 검색 칸(돋보기/지우기 단추)과 암호 칸으로도 써요.
// 부르는 곳: settings/qml/main.qml (설정 찾기), 설정 페이지 Accounts, Installed, Network, Recovery, System (qml/pages/).
import QtQuick
import DelayUI
import DelaySys
import "."

// Text field: `field` fill, radius 6, 1 px accent border when focused, magnifier or × at the right.
Rectangle {
    id: root
    property alias text: input.text
    property string placeholder: ""
    property bool search: true
    property bool password: false
    property real fontSize: 12.5
    property alias input: input
    // what a search should use: text plus the Hangul syllable still being composed (preedit), as Start and
    // the command bar do. `text` gets the syllable only when it is committed (next syllable, space, Enter).
    // 한글은 조합 중인 글자가 text에 아직 없어요. 검색에는 query를 써야 치는 대로 바로 찾아져요.
    readonly property string query: input.displayText
    signal accepted()
    signal escaped()
    signal keyDown()
    signal keyUp()
    implicitWidth: 280
    implicitHeight: 30
    radius: height / 2
    color: Theme.field
    border.width: 1
    border.color: input.activeFocus ? Theme.accent : (Theme.dark ? Qt.rgba(1, 1, 1, 0.10) : Theme.fieldBorder)

    TextInput {
        id: input
        anchors.left: parent.left; anchors.leftMargin: 9
        anchors.right: icon.left; anchors.rightMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        color: Theme.text1
        selectionColor: Theme.accent
        selectedTextColor: Theme.textOnAccentDark
        font.family: Theme.font
        font.pixelSize: root.fontSize
        clip: true
        echoMode: root.password ? TextInput.Password : TextInput.Normal
        activeFocusOnTab: true          // a Tab stop; focused = the accent border above
        onAccepted: root.accepted()
        // not taken here: a dialog around the field closes on Esc too
        Keys.onEscapePressed: (e) => { root.escaped(); e.accepted = false }
        Keys.onDownPressed: root.keyDown()
        Keys.onUpPressed: root.keyUp()
        SText {
            anchors.verticalCenter: parent.verticalCenter
            visible: input.text.length === 0
            text: root.placeholder
            role: "muted"
            font.pixelSize: root.fontSize
        }
    }
    SIcon {
        id: icon
        visible: root.search
        width: root.search ? size : 0
        anchors.right: parent.right; anchors.rightMargin: 9
        anchors.verticalCenter: parent.verticalCenter
        name: Qt.resolvedUrl(input.text.length > 0 ? "../glyphs/close.svg" : "../glyphs/search.svg")
        size: input.text.length > 0 ? 12 : 13
        tint: cma.containsMouse && input.text.length > 0 ? Theme.text1 : Theme.text2
        MouseArea { id: cma; anchors.fill: parent; anchors.margins: -7; hoverEnabled: true; enabled: input.text.length > 0; cursorShape: Qt.PointingHandCursor; onClicked: { input.text = ""; input.forceActiveFocus() } }
    }
    MouseArea { anchors.fill: parent; anchors.rightMargin: 28; cursorShape: Qt.IBeamCursor; onPressed: (m) => { input.forceActiveFocus(); m.accepted = false } }
}
