// 하는 일: 열린 창 목록(그룹 없음, 모든 화면·데스크톱) 하나를 셸 전체가 같이 써요.
// 부르는 곳: 싱글턴(DelayShell/qmldir). plasmoids/org.delayos.status(Windows 앱 수), org.delayos.topbar(활성 창 이름).
// One ungrouped, unfiltered TasksModel shared by the status area and the top bar (12-12: each had its own
// copy, so every window event was sorted and filtered twice). The dock keeps its own: it groups and pins.
pragma Singleton
import QtQuick
import org.kde.taskmanager as TaskManager

TaskManager.TasksModel {
    groupMode: TaskManager.TasksModel.GroupDisabled
    filterByVirtualDesktop: false
    filterByActivity: false
    filterByScreen: false
}
