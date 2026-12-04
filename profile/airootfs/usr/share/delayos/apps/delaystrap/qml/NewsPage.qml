import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// 뉴스: DelayStrap release notes shipped with DelayOS (news.json; no network).
Page {
    id: pg
    icon: "g:bag"
    title: qsTr("뉴스")
    subtitle: qsTr("DelayStrap 업데이트 소식")
    property var items: []
    Component.onCompleted: app.call("dsback.news", [], function(r) { if (Array.isArray(r)) pg.items = r })

    Repeater {
        model: pg.items
        Rectangle {
            Layout.fillWidth: true; Layout.preferredHeight: nc.implicitHeight + 32; radius: Theme.rXs; color: Theme.card
            ColumnLayout {
                id: nc
                x: 16; y: 16; width: parent.width - 32; spacing: 6
                RowLayout { spacing: 8
                    SText { text: modelData.title; font.weight: Font.DemiBold; font.pixelSize: 14 }
                    Rectangle { implicitWidth: vt.implicitWidth + 12; implicitHeight: 20; radius: 10; color: Theme.accentSoft
                        SText { id: vt; anchors.centerIn: parent; text: modelData.version; font.pixelSize: 11; color: Theme.accentText } }
                    SText { text: modelData.date; role: "sub" } }
                Repeater { model: modelData.items
                    SText { text: "• " + modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; role: "sub"; font.pixelSize: 12.5 } }
            }
        }
    }
}
