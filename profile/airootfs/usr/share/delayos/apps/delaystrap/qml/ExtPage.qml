// 하는 일: 확장 기능 페이지예요 — 함께 쓸 수 있는 도구의 링크만 모아 둔 곳이에요(설치·실행은 하지 않아요).
// 부르는 곳: main.qml 의 페이지 Loader(files.ext).
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// 확장 기능: vetted, optional Linux tools (links only; nothing is installed or run from here).
// Not offered: asset swappers (Roblox ToS / bans), paid or Windows-only tools (docs/ko/delaystrap.md).
Page {
    icon: "g:package"
    title: qsTr("확장 기능")
    subtitle: qsTr("Roblox와 함께 쓸 수 있는 Linux 도구입니다. 필수는 아닙니다.")

    SRow { icon: "g:terminal"; title: "Vinegar (Roblox Studio)"; subtitle: qsTr("Sober는 Studio를 지원하지 않습니다. VinegarHQ는 Studio에 Vinegar(오픈 소스, Wine)를 안내합니다."); chevron: true
           onClicked: sys.openUrl("https://vinegarhq.org/Vinegar/") }
    SRow { icon: "g:swap"; title: "Rojo"; subtitle: qsTr("Studio와 코드 편집기를 동기화하는 오픈 소스 도구(Studio가 있을 때만 의미가 있습니다)"); chevron: true
           onClicked: sys.openUrl("https://rojo.space/") }
    SRow { icon: "g:web"; title: qsTr("Roblox API 문서"); subtitle: qsTr("Roblox 엔진 API 참고 자료"); chevron: true
           onClicked: sys.openUrl("https://create.roblox.com/docs/reference/engine") }
    SRow { icon: "g:gamepad"; title: qsTr("DelayOS 게임 컨트롤"); subtitle: qsTr("게임패드와 키 배치 설정(DelayOS 설정)"); chevron: true
           onClicked: sys.detach(["delay-settings", "keymapping"]) }
    SText { role: "sub"; Layout.fillWidth: true; Layout.topMargin: 8; wrapMode: Text.Wrap
        text: qsTr("에셋 교체 도구(Fleasion 등), 유료 VPN(SwiftTunnel), Windows 전용 셰이더(RiShade/ReShade)는 계정 제재 위험이 있거나 Linux에서 동작하지 않아 넣지 않았습니다.") }
}
