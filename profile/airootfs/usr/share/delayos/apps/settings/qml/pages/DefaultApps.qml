// 하는 일: 설정 › 앱 › 기본 앱 페이지예요. 기본 웹 브라우저를 고르고, 파일 형식별 기본 앱 설정으로 보내 줘요.
// 부르는 곳: settings/qml/main.qml이 registry.js의 defaultapps 항목(file: "DefaultApps")을 보고 불러와요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys
import "../controls"

// 앱 › 기본 앱
SPage {
    id: pg
    property var d: ({ browser: "", browsers: [] })
    function refresh() { win.call("pkgs.defaults", [], function(r) { if (r && !r.error) pg.d = r }) }
    function bidx() { for (var i = 0; i < d.browsers.length; i++) if (d.browsers[i].id === d.browser) return i; return -1 }

    SRow {
        icon: "g:web"; title: qsTr("웹 브라우저")
        subtitle: pg.d.browsers.length ? qsTr("링크와 웹 페이지를 여는 앱") : qsTr("설치된 웹 브라우저가 없습니다. 딜레이스토어에서 설치하세요.")
        SDropdown {
            implicitWidth: 200
            model: pg.d.browsers.map(function(b) { return b.name })
            currentIndex: pg.bidx()
            displayText: index >= 0 && index < model.length ? model[index] : qsTr("선택 안 됨")
            onActivated: (i) => win.call("pkgs.set_browser", [pg.d.browsers[i].id], function(r) {
                if (r && r.ok) win.toast(qsTr("기본 브라우저를 바꿨습니다")); else win.toast(qsTr("기본 브라우저를 바꾸지 못했습니다"), "g:cross")
                pg.refresh()
            })
        }
    }
    SRow { icon: "starred-symbolic"; title: qsTr("파일 형식별 기본 앱"); subtitle: qsTr("이메일, 음악, 동영상, 사진, 문서 등"); chevron: true; onClicked: sys.detach(["kcmshell6", "kcm_componentchooser"]) }
    SRow { icon: "window-duplicate"; title: qsTr("Windows 프로그램 (.exe, .msi)"); subtitle: qsTr("딜레이엔진으로 엽니다"); chevron: true; onClicked: pg.navigate("appsupport#windows") }
    SRow { icon: "g:apk"; title: qsTr("Android 앱 (.apk)"); subtitle: qsTr("Android 앱 지원으로 설치합니다"); chevron: true; onClicked: pg.navigate("appsupport#android") }
}
