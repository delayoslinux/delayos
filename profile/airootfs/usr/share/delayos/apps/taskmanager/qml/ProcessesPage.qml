// 하는 일: 프로세스 페이지예요. 위쪽 단추들(새 작업 실행, 작업 끝내기, 효율성 모드, 보기)과 앱별로 묶은 프로세스 표.
// 부르는 곳: taskmanager/qml/Main.qml (Component procPage → pageLoader).
import QtQuick
import DelayUI

// 프로세스: toolbar (새 작업 실행 / 작업 끝내기 / 효율성 모드 / 보기 ˅) + grouped process table.
Item {
    id: page
    property string sel: table.selectedKey
    readonly property bool canAct: sel !== "" && !sel.startsWith("h:")
    property bool efficient: false
    onSelChanged: efficient = canAct && backend.isEfficient(sel)

    Text {
        x: 14; y: 14
        text: qsTr("프로세스")
        font.family: Theme.font; font.pixelSize: 16; font.weight: Font.DemiBold
        color: Theme.text1
    }
    Row {
        anchors.right: parent.right
        anchors.rightMargin: 10
        y: 8
        spacing: 2
        TButton { variant: "ghost"; iconName: "run"; text: qsTr("새 작업 실행"); font.weight: Font.Normal; fontSize: 12; onClicked: page.popup(runDlgL).open() }
        TButton { variant: "ghost"; iconName: "ban"; text: qsTr("작업 끝내기"); font.weight: Font.Normal; fontSize: 12; enabled: page.canAct; onClicked: backend.endTask(page.sel) }
        TButton {
            variant: "ghost"; iconName: "leaf"; text: qsTr("효율성 모드"); font.weight: Font.Normal; fontSize: 12
            enabled: page.canAct
            checkable: true
            checked: page.efficient
            onClicked: page.efficient = backend.toggleEfficiency(page.sel)
        }
        TButton { id: viewBtn; variant: "ghost"; iconName: "eye"; text: qsTr("보기"); chevron: true; font.weight: Font.Normal; fontSize: 12; onClicked: page.popup(viewMenuL).popup(viewBtn, 0, viewBtn.height + 2) }
    }

    ProcTable {
        id: table
        anchors.fill: parent
        anchors.topMargin: 44
        model: backend.rows
        sortKey: backend.sortKey()
        focus: true
        columns: [
            { title: qsTr("이름"), w: 0, sort: "name" },
            { title: qsTr("상태"), role: "status", w: 130 },
            { title: "CPU", role: "cpu", w: 80, align: "right", heat: "hcpu", sort: "cpu" },
            { title: qsTr("메모리"), role: "mem", w: 96, align: "right", heat: "hmem", sort: "mem" },
            { title: qsTr("디스크"), role: "disk", w: 90, align: "right", heat: "hdisk", sort: "disk" },
            { title: qsTr("네트워크"), role: "net", w: 84, align: "right", sort: "net" }
        ]
        totals: ({ cpu: Math.round(backend.totals.cpu * 10) / 10 + "%", mem: Math.round(backend.totals.mem) + "%",
                   disk: Math.round(backend.totals.disk) + "%", net: Math.round(backend.totals.net) + "%" })
        onSortRequested: (k) => { backend.sortBy(k); sortKey = backend.sortKey() }
        onContextMenu: (key, x, y) => page.popup(ctxL).popup()
    }

    // 주의(성능): 이걸 바꾸면 느려져요 — 메뉴 둘과 대화 상자는 처음 열 때 만들어요(Loader). 바로 만들면 이 페이지에 올 때마다 그만큼 더 걸려요
    // the two menus and the dialog are built when first opened, not with every visit of the page
    function popup(loader) { loader.active = true; return loader.item }
    Loader { id: ctxL; active: false; sourceComponent: TMenu {
        id: ctx
        TMenuItem { text: qsTr("작업 끝내기"); iconName: "ban"; shortcut: "Delete"; onTriggered: backend.endTask(page.sel) }
        TMenuItem { text: page.efficient ? qsTr("효율성 모드 끄기") : qsTr("효율성 모드"); iconName: "leaf"; onTriggered: page.efficient = backend.toggleEfficiency(page.sel) }
        TMenuSeparator {}
        TMenuItem {
            text: qsTr("PID 복사"); iconName: "copy"
            onTriggered: delayApp.copyText((JSON.parse(backend.rowInfo(page.sel)).pids || []).join(" "))   // {} when the process has ended
        }
    } }
    Loader { id: viewMenuL; active: false; sourceComponent: TMenu {
        id: viewMenu
        TMenuItem { text: qsTr("지금 새로 고침"); iconName: "refresh"; shortcut: "F5"; onTriggered: backend.tick() }
        TMenuSeparator {}
        TMenuItem { text: qsTr("업데이트 속도: 높음"); checkable: true; checked: backend.interval === 500; onTriggered: backend.interval = 500 }
        TMenuItem { text: qsTr("업데이트 속도: 보통"); checkable: true; checked: backend.interval === 1000 || backend.interval === 2000; onTriggered: backend.interval = 1000 }   // 2 s: the potato tier's normal
        TMenuItem { text: qsTr("업데이트 속도: 낮음"); checkable: true; checked: backend.interval === 4000; onTriggered: backend.interval = 4000 }
        TMenuItem { text: qsTr("일시 중지"); checkable: true; checked: backend.interval === 0; onTriggered: backend.interval = 0 }
    } }

    Loader { id: runDlgL; active: false; sourceComponent: TDialog {
        id: runDlg
        title: qsTr("새 작업 만들기")
        text: qsTr("열 프로그램, 폴더, 문서 또는 인터넷 리소스의 이름을 입력하세요.")
        buttons: [qsTr("확인"), qsTr("취소")]
        TField { id: cmd; width: parent.width; placeholderText: qsTr("예: konsole"); Keys.onReturnPressed: { runDlg.buttonClicked(0); runDlg.close() } }
        onOpened: { cmd.text = ""; cmd.forceActiveFocus() }
        onButtonClicked: (i) => { if (i === 0 && !backend.runTask(cmd.text)) win.toast.show(qsTr("“%1”을(를) 찾을 수 없어요.").arg(cmd.text), "info") }
    } }
}
