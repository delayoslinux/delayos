// 하는 일: 드라이브 속성 대화 상자예요. 이름, 종류, 파일 시스템, 사용 중·여유 공간, 용량과 도넛 그림을 보여 줘요.
// 부르는 곳: files/qml/Main.qml 의 Loader drvProps (속성을 처음 열 때 props.showFor() 가 만들어요).
import QtQuick
import QtQuick.Shapes
import DelayUI

// 주의(성능): 이걸 바꾸면 느려져요 — 이 대화 상자는 처음 열 때만 만들어요 (Main.qml 의 Loader). 창을 띄울 때 같이 만들지 마세요
// 드라이브 속성 (Windows' 로컬 디스크 속성 › 일반): name, 종류, 파일 시스템, 사용 중 / 여유 공간 (bytes and
// short form, with their colour), 용량, a donut of used vs free, device and mount point.
// Loaded the first time it is needed (QtQuick.Shapes is not part of the window's start-up).
TDialog {
    id: dp
    property var v: ({})
    function showFor(p) {
        v = backend.volumeInfo(p)
        if (!v || v.total === undefined) return
        title = (v.name || qsTr("로컬 디스크")) + qsTr(" 속성")
        open()
    }
    buttons: [qsTr("확인")]
    dialogWidth: 440

    Row {
        spacing: 12
        TIcon { name: "drive"; size: 28; color: Theme.text1; anchors.verticalCenter: parent.verticalCenter }
        Text { text: dp.v.name || ""; font.family: Theme.font; font.pixelSize: 14; font.weight: Font.DemiBold; color: Theme.text1; anchors.verticalCenter: parent.verticalCenter }
    }
    Rectangle { width: parent ? parent.width : 300; height: 1; color: Theme.divider }
    Repeater {
        model: [[qsTr("종류"), dp.v.kind], [qsTr("파일 시스템"), dp.v.fs], [qsTr("장치"), dp.v.device], [qsTr("마운트 위치"), dp.v.mount]]
            .concat(dp.v.model ? [[qsTr("디스크"), dp.v.model]] : [])
        delegate: Row {
            required property var modelData
            width: parent ? parent.width : 300
            Text { width: 110; text: modelData[0]; font.family: Theme.font; font.pixelSize: 12; color: Theme.text2 }
            Text { width: parent.width - 110; text: modelData[1] || "—"; font.family: Theme.font; font.pixelSize: 12; color: Theme.text1; elide: Text.ElideMiddle }
        }
    }
    Rectangle { width: parent ? parent.width : 300; height: 1; color: Theme.divider }
    Repeater {
        model: [[qsTr("사용 중인 공간"), dp.v.usedBytes, dp.v.usedText, Theme.accent],
                [qsTr("여유 공간"), dp.v.freeBytes, dp.v.freeText, Theme.sliderTrack]]
        delegate: Row {
            required property var modelData
            width: parent ? parent.width : 300
            Rectangle { width: 12; height: 12; radius: 3; color: modelData[3]; anchors.verticalCenter: parent.verticalCenter }
            Item { width: 8; height: 1 }
            Text { width: 110; text: modelData[0]; font.family: Theme.font; font.pixelSize: 12; color: Theme.text2 }
            Text { width: parent.width - 200; text: modelData[1] || ""; font.family: Theme.font; font.pixelSize: 12; color: Theme.text1; horizontalAlignment: Text.AlignRight }
            Text { width: 70; text: modelData[2] || ""; font.family: Theme.font; font.pixelSize: 12; color: Theme.text1; horizontalAlignment: Text.AlignRight }
        }
    }
    Rectangle { width: parent ? parent.width : 300; height: 1; color: Theme.divider }
    Row {
        width: parent ? parent.width : 300
        Item { width: 20; height: 1 }
        Text { width: 110; text: qsTr("용량"); font.family: Theme.font; font.pixelSize: 12; color: Theme.text2 }
        Text { width: parent.width - 200; text: dp.v.totalBytes || ""; font.family: Theme.font; font.pixelSize: 12; color: Theme.text1; horizontalAlignment: Text.AlignRight }
        Text { width: 70; text: dp.v.totalText || ""; font.family: Theme.font; font.pixelSize: 12; font.weight: Font.DemiBold; color: Theme.text1; horizontalAlignment: Text.AlignRight }
    }
    Item {
        width: parent ? parent.width : 300
        height: 150
        Item {
            id: donut
            anchors.horizontalCenter: parent.horizontalCenter
            y: 6
            width: 112; height: 112
            property real shown: 0
            // the used arc grows in when the dialog opens
            NumberAnimation on shown { id: grow; running: false; from: 0; to: dp.v.ratio || 0; duration: Theme.motion > 0 ? 420 : 0; easing.type: Easing.OutCubic }
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: Theme.sliderTrack; strokeWidth: 22; fillColor: "transparent"
                    PathAngleArc { centerX: 56; centerY: 56; radiusX: 45; radiusY: 45; startAngle: 0; sweepAngle: 360 }
                }
                ShapePath {
                    strokeColor: Theme.accent; strokeWidth: 22; fillColor: "transparent"; capStyle: ShapePath.FlatCap
                    PathAngleArc { centerX: 56; centerY: 56; radiusX: 45; radiusY: 45; startAngle: -90; sweepAngle: 360 * donut.shown }
                }
            }
            Text { anchors.centerIn: parent; text: Math.round((dp.v.ratio || 0) * 100) + "%"; font.family: Theme.font; font.pixelSize: 15; font.weight: Font.DemiBold; color: Theme.text1 }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: donut.bottom; anchors.topMargin: 8
            text: qsTr("드라이브 ") + (dp.v.mount || "")
            font.family: Theme.font; font.pixelSize: 12; color: Theme.text2
        }
    }
    onOpened: { donut.shown = 0; grow.restart() }
}
