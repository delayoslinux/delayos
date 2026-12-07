// 하는 일: 프로세스 표의 칸 하나예요 (CPU, 메모리 같은 값). 값이 클수록 바탕색이 진해져요.
// 부르는 곳: taskmanager/qml/ProcTable.qml (줄마다 ProcCell 일곱 개).
import QtQuick
import DelayUI

// One usage cell of a process row (ProcTable): the heat tint (accent, 0 to 35 % by value) with the value on it.
Rectangle {
    id: cell
    property var col: null            // column description of ProcTable.columns; null: no such column in this table
    property var rowModel: null       // the row's model object
    visible: !!col
    height: parent ? parent.height - 2 : 0
    anchors.verticalCenter: parent ? parent.verticalCenter : undefined
    // 주의(성능): 이걸 바꾸면 느려져요 — 줄 수 × 7 개가 만들어지는 칸이에요. 여기에 물건이나 바인딩을 하나 더하면 그만큼 곱해져요
    color: col && col.heat && rowModel ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.35 * (rowModel[col.heat] || 0)) : "transparent"
    Text {
        anchors.verticalCenter: parent.verticalCenter
        x: cell.col && cell.col.align === "right" ? cell.width - width - 10 : 10
        width: Math.min(implicitWidth, cell.width - 20)
        text: cell.col && cell.rowModel && cell.rowModel[cell.col.role] !== undefined ? String(cell.rowModel[cell.col.role]) : ""
        font.family: Theme.font; font.pixelSize: 12
        color: cell.col && cell.col.role === "status" ? Theme.text2 : Theme.text1
        elide: Text.ElideRight
    }
}