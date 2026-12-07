// 하는 일: 글자를 시스템 클립보드에 복사해요 (보이지 않는 TextEdit 를 이용).
// 부르는 곳: 클립보드/이모지 패널(plasmoids/org.delayos.clipboard/contents/ui/ClipEmojiPanel.qml).
import QtQuick

// Copies text to the system clipboard (Start / Command bar answers: "Enter copies").
TextEdit {
    id: te
    visible: false
    function copyText(t) {
        te.text = t
        te.selectAll()
        te.copy()
        te.text = ""
    }
}
