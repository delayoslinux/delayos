// 하는 일: 셸에 하나뿐인 KRunner(Milou) 검색 모델이에요. 시작 메뉴와 검색 창이 번갈아 써요.
// 부르는 곳: 싱글턴(DelayShell/qmldir). DelayShell/SearchModel.qml 만 써요.
pragma Singleton
import QtQuick
import org.kde.milou as Milou

// The one KRunner (Milou) model of the shell. Start and the command bar each had their own: two runner
// managers, every runner plugin loaded twice with its own thread, for two popups of which only one is
// ever typed into at a time. They take turns now: `owner` is the SearchModel whose query is being answered.
// 주의(성능): 이걸 바꾸면 느려져요 — 검색 모델은 하나만 둬요. 팝업마다 두면 러너 플러그인과 스레드가 전부 두 벌이 돼요
Milou.ResultsModel {
    property var owner: null
    limit: 12
}