// 하는 일: 한 줄짜리 글자 입력 칸이에요.
// 부르는 곳: delaystrap과 store의 QML. 설정 페이지는 settings/qml/controls/의 같은 이름 파일을 대신 써요.
import QtQuick
import DelayUI

// Text field: `field` fill, radius 6, 1 px accent border when focused, magnifier or × at the right.
Rectangle {
    id: root
    property alias text: input.text
    property string placeholder: ""
    property bool search: true
    property bool password: false
    property real fontSize: 12.5
    property alias input: input
    // 검색에는 text 말고 이 값을 써요. 아직 조합 중인 한글 글자까지 들어 있어요.
    // what a search should use: text plus the Hangul syllable still being composed (preedit), as Start and
    // the command bar do. `text` gets the syllable only when it is committed (next syllable, space, Enter).
    readonly property string query: input.displayText
    signal accepted()
    // Enter, or the field lost the focus (Tab, a click into another field, the window left): for fields that
    // save what was typed. Enter gives accepted() as well; a field uses one of the two.
    signal editingFinished()
    signal escaped()
    signal keyDown()
    signal keyUp()
    implicitWidth: 278
    implicitHeight: 30
    radius: height / 2
    color: Theme.field
    border.width: 1
    border.color: input.activeFocus ? Theme.accent : Theme.fieldBorder

    TextInput {
        id: input
        anchors.left: parent.left; anchors.leftMargin: 8
        anchors.right: icon.left; anchors.rightMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        color: Theme.text1
        selectionColor: Theme.accent
        selectedTextColor: "#FFFFFF"
        font.family: Theme.font
        font.pixelSize: root.fontSize
        clip: true
        echoMode: root.password ? TextInput.Password : TextInput.Normal
        activeFocusOnTab: true          // a Tab stop; focused = the accent border above
        onAccepted: root.accepted()
        onEditingFinished: root.editingFinished()
        Keys.onEscapePressed: root.escaped()
        Keys.onDownPressed: root.keyDown()
        Keys.onUpPressed: root.keyUp()
        SText {
            anchors.verticalCenter: parent.verticalCenter
            visible: input.text.length === 0 && !input.preeditText      // (the Hangul syllable being composed is not in text yet)
            text: root.placeholder
            role: "muted"
            font.pixelSize: root.fontSize
        }
    }
    SIcon {
        id: icon
        visible: root.search
        anchors.right: parent.right; anchors.rightMargin: 9
        anchors.verticalCenter: parent.verticalCenter
        name: input.text.length > 0 ? "edit-clear-symbolic" : "search-symbolic"
        size: input.text.length > 0 ? 11 : 13
        MouseArea { anchors.fill: parent; anchors.margins: -6; enabled: input.text.length > 0; cursorShape: Qt.PointingHandCursor; onClicked: { input.text = ""; input.forceActiveFocus() } }
    }
    MouseArea { anchors.fill: parent; anchors.rightMargin: 28; cursorShape: Qt.IBeamCursor; onPressed: (m) => { input.forceActiveFocus(); m.accepted = false } }
}
