// 하는 일: 작업 관리자 창 전체예요. 위쪽 검색 칸, 왼쪽 메뉴, 오른쪽에 고른 페이지를 보여 줘요.
// 부르는 곳: taskmanager/main.py 의 main() 이 run(..., "qml/Main.qml") 으로 띄워요.
import QtQuick
import QtQuick.Window
import DelayUI

// 작업 관리자 (§9.5): search field on top, collapsible left rail, content pane (card colour, rounded top-left).
TWindow {
    id: win
    width: Math.min(1180, Screen.desktopAvailableWidth - 60)
    height: Math.min(768, Screen.desktopAvailableHeight - 60)
    minimumWidth: 820
    minimumHeight: 460
    title: qsTr("작업 관리자")

    property string page: backend.getStartPage()
    property bool railOpen: true
    readonly property bool live: page === "processes" || page === "performance" || page === "details" || page === "users" || page === "apphistory"

    // 주의(성능): 이걸 바꾸면 느려져요 — 이 한 줄이 창이 안 보이거나 숫자가 없는 페이지일 때 새로 고침을 멈춰요. 없애면 숨어서도 CPU 를 써요
    // refresh only while visible and on a live page
    Binding { target: backend; property: "active"; value: win.visible && backend.exposed && win.live }
    // The page the Loader holds. On a switch the old page goes first: its table would otherwise follow the
    // list of the new page row by row (other rows, other order) only to be destroyed a moment later.
    property string shown: ""
    // 순서가 중요해요: 옛 페이지를 먼저 없애고(shown = "") → 백엔드에 새 페이지를 알리고 → 새 페이지를 만들어요
    function showPage() { shown = ""; backend.setPage(page); shown = page }
    onPageChanged: showPage()
    Component.onCompleted: showPage()    // The window list comes from KWin (a script loaded over D-Bus, three round trips): asked for when the
    // first frame is on screen instead of before it. The timer covers a window that never gets a frame.
    property bool tracked: false
    function track() { if (!tracked) { tracked = true; backend.startWindowTracking() } }
    Connections { target: win; enabled: !win.tracked; function onFrameSwapped() { win.track() } }
    Timer { interval: 1500; running: !win.tracked; onTriggered: win.track() }
    onClosing: backend.shutdown()
    Connections { target: delayApp; function onActivated(args) { win.raise(); win.requestActivate(); delayApp.raiseWindow() } }
    Connections { target: backend; function onToast(msg) { win.toast.show(msg, "info") } }

    readonly property var pages: [
        ["processes", qsTr("프로세스"), "grid"], ["performance", qsTr("성능"), "activity"], ["apphistory", qsTr("앱 기록"), "history"],
        ["startup", qsTr("시작 앱"), "gauge"], ["users", qsTr("사용자"), "users"], ["details", qsTr("세부 정보"), "list"], ["services", qsTr("서비스"), "package"]
    ]

    // search row (sits right under the title bar, centred)
    Item {
        id: searchRow
        width: parent.width
        height: 42
        TField {
            id: search
            anchors.centerIn: parent
            width: 360
            height: 30
            iconName: "search"
            clearable: true
            placeholderText: qsTr("이름 또는 PID를 입력하여 검색")
            onDisplayTextChanged: backend.setFilter(displayText)     // with the syllable being composed
            Keys.onEscapePressed: text = ""
        }
    }

    // left rail
    Item {
        id: rail
        y: searchRow.height
        width: win.railOpen ? 200 : 48
        height: parent.height - y
        Column {
            x: 4
            width: parent.width - 8
            spacing: 2
            TIconButton { x: 2; iconName: "menu"; box: 36; iconSize: 17; iconColor: Theme.text1; tip: win.railOpen ? qsTr("탐색 축소") : qsTr("탐색 확장"); onClicked: win.railOpen = !win.railOpen }
            Item { width: 1; height: 4 }
            Repeater {
                model: win.pages
                delegate: TNavItem {
                    required property var modelData
                    width: parent.width
                    height: 36
                    collapsed: !win.railOpen
                    text: modelData[1]
                    iconName: modelData[2]
                    iconColor: Theme.text1
                    selected: win.page === modelData[0]
                    onClicked: win.page = modelData[0]
                }
            }
        }
        TNavItem {
            x: 4; width: parent.width - 8; height: 36
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 10
            collapsed: !win.railOpen
            text: qsTr("설정"); iconName: "settings"; iconColor: Theme.text1
            selected: win.page === "settings"
            onClicked: win.page = "settings"
        }
    }

    // content pane
    Rectangle {
        id: pane
        x: rail.width
        y: searchRow.height
        width: parent.width - x
        height: parent.height - y + radius
        radius: Theme.rSm
        color: Theme.card
        Rectangle { width: parent.radius; height: parent.radius; anchors.right: parent.right; color: parent.color }
        Loader {
            id: pageLoader
            anchors.fill: parent
            focus: true          // the page's own focus (the process table) gets the keys when the window opens
            anchors.bottomMargin: pane.radius
            sourceComponent: ({ processes: procPage, apphistory: histPage, startup: startupPage,
                                users: usersPage, details: detailsPage, services: servicesPage, settings: settingsPage })[win.shown] || null
            // page change: the new page is complete (at 35 % opacity) in its first frame and settles in from there
            // (opacity + translation of the whole page, nothing is laid out again)
            transform: Translate { id: pageShift; y: 0 }
            onLoaded: if (Theme.motion > 0 && win.tracked) { pageIn.stop(); opacity = 0.35; pageShift.y = 10; Theme.startAfterFrame(pageLoader, pageIn) }
            ParallelAnimation {
                id: pageIn
                NumberAnimation { target: pageLoader; property: "opacity"; to: 1; duration: Theme.pageMs; easing.type: Easing.OutCubic }
                NumberAnimation { target: pageShift; property: "y"; to: 0; duration: Theme.pageMs; easing.type: Easing.OutCubic }
            }
        }

        // 주의(성능): 이걸 바꾸면 느려져요 — 성능 페이지는 한 번 만들면 숨기기만 해요. 올 때마다 새로 만들면 그래프 여섯 개를 다시 그려서 클릭이 굼떠요
        // 성능 is kept once it was built (it has no rows of the shared table model, and its six graphs were
        // created again at every visit, most of the time of that click). Hidden it costs nothing: the backend
        // only makes its data while it is the page shown.
        Loader {
            id: perfLoader
            anchors.fill: parent
            anchors.bottomMargin: pane.radius
            active: false
            visible: win.shown === "performance"
            onVisibleChanged: if (visible) active = true
            sourceComponent: perfPage
            TPageIn { target: perfLoader }
        }
    }

    Component { id: procPage; ProcessesPage {} }
    Component { id: perfPage; PerformancePage {} }
    Component { id: startupPage; StartupPage {} }
    Component { id: servicesPage; ServicesPage {} }
    Component { id: settingsPage; SettingsPage {} }
    Component {
        id: detailsPage
        SimpleTablePage {
            title: qsTr("세부 정보")
            columns: [{ title: qsTr("이름"), w: 0, sort: "name" }, { title: "PID", role: "pid", w: 80, align: "right" },
                      { title: qsTr("상태"), role: "status", w: 110 }, { title: qsTr("사용자 이름"), role: "user", w: 120 },
                      { title: "CPU", role: "cpu", w: 80, align: "right", sort: "cpu" }, { title: qsTr("메모리"), role: "mem", w: 100, align: "right", sort: "mem" },
                      { title: qsTr("스레드"), role: "threads", w: 70, align: "right" }, { title: qsTr("명령줄"), role: "cmd", w: 260 }]
        }
    }
    Component {
        id: usersPage
        SimpleTablePage {
            title: qsTr("사용자")
            columns: [{ title: qsTr("사용자"), w: 0 }, { title: qsTr("상태"), role: "status", w: 160 },
                      { title: "CPU", role: "cpu", w: 90, align: "right", heat: "hcpu" }, { title: qsTr("메모리"), role: "mem", w: 110, align: "right", heat: "hmem" },
                      { title: qsTr("디스크"), role: "disk", w: 100, align: "right", heat: "hdisk" }]
        }
    }
    Component {
        id: histPage
        SimpleTablePage {
            title: qsTr("앱 기록")
            subtitle: qsTr("지금 열려 있는 앱이 지금까지 사용한 리소스")
            columns: [{ title: qsTr("이름"), w: 0 }, { title: qsTr("CPU 시간"), role: "status", w: 140, align: "right" },
                      { title: qsTr("메모리"), role: "mem", w: 120, align: "right" }, { title: qsTr("디스크"), role: "disk", w: 120, align: "right" }]
        }
    }

    Shortcut { sequence: "Ctrl+F"; onActivated: search.forceActiveFocus() }
    Shortcut { sequence: "F5"; onActivated: backend.tick() }
}
