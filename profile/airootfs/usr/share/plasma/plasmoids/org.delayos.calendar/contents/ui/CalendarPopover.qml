// 하는 일: 달력 팝업의 내용이에요 (오늘 날짜, 달 넘기기, 7x6 날짜 칸).
// 부르는 곳: plasmoids/org.delayos.calendar/contents/ui/main.qml (LazyPopup).
import QtQuick
import DelayUI
import DelayShell

// §6.4: 295x309 glass, padding 14. Header "2026년 11월 24일 화요일", month row with ^ / v,
// "오늘" when away from the current month, Sunday-first weekday row, 7x6 grid, today = accent circle.
PopupWindow {
    id: cal
    panelWidth: 295
    panelHeight: 309
    radius: Theme.rPopup

    readonly property var loc: Qt.locale(Tr.ko ? "ko_KR" : "en_US")
    property date today: new Date()
    property int viewYear: today.getFullYear()
    property int viewMonth: today.getMonth()          // 0-based
    readonly property bool atToday: viewYear === today.getFullYear() && viewMonth === today.getMonth()
    readonly property int firstDow: loc.firstDayOfWeek % 7   // 0 = Sunday (ko_KR)

    // only a new day is a change: a new Date object every open / minute re-evaluated the 42 cells and the header
    // 주의(성능): 이걸 바꾸면 느려져요 — 날짜가 바뀔 때만 today 를 바꿔요. 매번 새 Date 를 넣으면 42칸과 제목을 전부 다시 계산해요
    function syncToday() { const n = new Date(); if (n.toDateString() !== today.toDateString()) today = n }
    onAboutToShow: {
        syncToday()
        viewYear = today.getFullYear()
        viewMonth = today.getMonth()
    }
    function shift(d) {
        monthDir = d
        let m = viewMonth + d, y = viewYear
        while (m < 0) { m += 12; y-- }
        while (m > 11) { m -= 12; y++ }
        viewMonth = m
        viewYear = y
    }
    // the month changes in place: the new days are drawn in the frame of the click / key / wheel notch and
    // settle from 50 % and 10 px on the side they come from (next month from below, previous from above)
    // Keyed on year * 12 + month: 오늘 from the same month of another year changes only the year (it did not
    // move before). A change without a direction (the second half of shift(), the reset on open) leaves a
    // running motion alone.
    property int monthDir: 0
    readonly property int viewKey: viewYear * 12 + viewMonth
    onViewKeyChanged: {
        if (monthDir === 0) return
        monthIn.stop()
        if (!shown || Theme.motion <= 0) { monthDir = 0; return }
        monthIn.dy = monthDir * 10
        monthDir = 0
        monthIn.start()
    }
    ParallelAnimation {
        id: monthIn
        property real dy: 0
        NumberAnimation { target: days; property: "opacity"; from: 0.5; to: 1; duration: Theme.swapMs; easing.type: Easing.OutCubic }
        NumberAnimation { target: daysShift; property: "y"; from: monthIn.dy; to: 0; duration: Theme.swapMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeOut }
    }
    // 42 cells starting on the week day before/at the 1st
    readonly property var cells: {
        const first = new Date(viewYear, viewMonth, 1)
        const lead = (first.getDay() - firstDow + 7) % 7
        let out = []
        for (let i = 0; i < 42; i++) {
            const d = new Date(viewYear, viewMonth, 1 - lead + i)
            out.push({ day: d.getDate(), inMonth: d.getMonth() === viewMonth,
                       isToday: d.toDateString() === today.toDateString() })
        }
        return out
    }
    // midnight refresh only while visible (no polling otherwise)
    // 주의(성능): 이걸 바꾸면 느려져요 — 달력이 보일 때만 도는 타이머예요. 항상 돌게 하면 쉬는 동안에도 1분마다 깨어나요
    Timer {
        running: cal.visible
        interval: 60000
        repeat: true
        onTriggered: cal.syncToday()
    }

    FocusScope {
        anchors.fill: parent
        anchors.margins: 14
        focus: true
        Keys.onEscapePressed: cal.close()
        Keys.onUpPressed: cal.shift(-1)
        Keys.onDownPressed: cal.shift(1)

        Text {
            id: header
            width: parent.width
            text: !Tr.ko ? cal.today.toLocaleDateString(cal.loc, "dddd, MMMM d, yyyy")
                  : cal.today.getFullYear() + "년 " + (cal.today.getMonth() + 1) + "월 " + cal.today.getDate() + "일 "
                  + cal.loc.dayName(cal.today.getDay(), Locale.LongFormat)
            elide: Text.ElideRight
            font.family: Theme.font
            font.pixelSize: 15
            font.weight: Font.DemiBold
            color: Theme.text1
        }
        Item {
            id: monthRow
            y: header.height + 10
            width: parent.width
            height: 24
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: !Tr.ko ? cal.loc.standaloneMonthName(cal.viewMonth, Locale.LongFormat) + " " + cal.viewYear
                    : cal.viewYear + "년 " + (cal.viewMonth + 1) + "월"
                font.family: Theme.font
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: Theme.text1
            }
            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Text {
                    visible: !cal.atToday
                    anchors.verticalCenter: parent.verticalCenter
                    rightPadding: 6
                    text: Tr.t("오늘")
                    font.family: Theme.font
                    font.pixelSize: 12
                    color: todayMouse.containsMouse ? Theme.accent : Theme.text1
                    MouseArea {
                        id: todayMouse
                        anchors.fill: parent
                        anchors.margins: -4
                        hoverEnabled: true
                        onClicked: {
                            const t = cal.today.getFullYear() * 12 + cal.today.getMonth(), v = cal.viewYear * 12 + cal.viewMonth
                            cal.monthDir = t > v ? 1 : -1
                            cal.viewYear = cal.today.getFullYear(); cal.viewMonth = cal.today.getMonth()
                        }
                    }
                }
                Repeater {
                    model: [{ g: "chevron-up", d: -1 }, { g: "chevron-down", d: 1 }]
                    delegate: Rectangle {
                        required property var modelData
                        width: 22
                        height: 22
                        radius: Theme.rSm
                        color: navMouse.containsMouse ? Theme.hoverStrong : "transparent"
                        Glyph { anchors.centerIn: parent; name: parent.modelData.g; size: 14; color: Theme.text2 }
                        MouseArea { id: navMouse; anchors.fill: parent; hoverEnabled: true; onClicked: cal.shift(parent.modelData.d) }
                    }
                }
            }
        }
        Row {
            id: weekRow
            y: monthRow.y + monthRow.height + 6
            Repeater {
                model: 7
                delegate: Text {
                    required property int index
                    width: 267 / 7
                    horizontalAlignment: Text.AlignHCenter
                    text: cal.loc.dayName((cal.firstDow + index) % 7, Locale.NarrowFormat)
                    font.family: Theme.font
                    font.pixelSize: 11
                    color: Theme.text3
                }
            }
        }
        Grid {
            id: days
            y: weekRow.y + weekRow.height + 4
            columns: 7
            transform: Translate { id: daysShift }
            // 42 fixed cells that read the month's days: a month change updates them in place (it used to
            // destroy and build all 42 cells, the array being a new model)
            // 주의(성능): 이걸 바꾸면 느려져요 — 42칸은 고정이고 내용만 바꿔요. 배열을 모델로 쓰면 달을 넘길 때마다 42칸을 새로 만들어요
            Repeater {
                model: 42
                delegate: Item {
                    required property int index
                    readonly property var modelData: cal.cells[index]
                    width: 267 / 7
                    height: 34
                    Rectangle {
                        anchors.centerIn: parent
                        width: 28
                        height: 28
                        radius: 14
                        color: parent.modelData.isToday ? Theme.accent
                             : (dayMouse.containsMouse ? Theme.hoverStrong : "transparent")
                    }
                    Text {
                        anchors.centerIn: parent
                        text: parent.modelData.day
                        opacity: parent.modelData.inMonth ? 1 : 0.35
                        font.family: Theme.font
                        font.pixelSize: 12
                        font.weight: parent.modelData.isToday ? Font.DemiBold : Font.Normal
                        color: parent.modelData.isToday ? Theme.textOnAccent : Theme.text1
                    }
                    MouseArea { id: dayMouse; anchors.fill: parent; hoverEnabled: true }
                }
            }
        }
        WheelHandler {
            // a notch (120) is a month; touchpads send many small deltas, and sideways scrolling (y = 0) is not a month
            property real acc: 0
            onWheel: event => {
                if (event.angleDelta.y === 0) return
                acc += event.angleDelta.y
                while (Math.abs(acc) >= 120) {
                    cal.shift(acc > 0 ? -1 : 1)
                    acc -= acc > 0 ? 120 : -120
                }
            }
        }
    }
}
