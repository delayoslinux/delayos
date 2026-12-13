# 키보드 단축키

DelayOS는 Windows 11과 같은 단축키를 씁니다. **Win**은 키보드의 Windows 키입니다(KDE에서는 Meta).
같은 목록이 설정 › 시간 및 언어 › 키보드 단축키에 있습니다. 키는 KDE 단축키 설정(`kcmshell6 kcm_keys`,
그 페이지의 "단축키 바꾸기")에서 바꾸거나 끌 수 있습니다.

## 기본

| 키 | 동작 | 설정 위치 |
|---|---|---|
| Win | 시작 메뉴 | `org.delayos.start` (Plasma 런처 메뉴) |
| Win+S, Win+Q | 검색 (명령 표시줄) | Win+S: 명령 표시줄 위젯 단축키(패널 레이아웃), Win+Q: `delay-search.desktop` |
| Win+R | 실행: 명령 표시줄을 명령 입력 상태(`>`)로 열기, 터미널에서 실행 | `kglobalaccel/org.delayos.run.desktop` |
| Win+I | 설정 | `org.delayos.Settings.desktop` |
| Win+E | 파일 탐색기 | `org.delayos.Files.desktop` |
| Win+A | 빠른 설정 (제어 센터) | 제어 센터 위젯 단축키 |
| Win+N | 알림 (알림 목록이 있는 제어 센터) | `kglobalaccel/org.delayos.notifications.desktop` |
| Win+X | 빠른 링크 메뉴 | `org.delayos.winx` 위젯 단축키 |
| Win+V | 클립보드 기록 | `org.delayos.clipboard` 위젯 단축키 |
| Win+. 또는 Win+; | 이모지 패널 | `kglobalaccel/org.delayos.emoji-panel.desktop` |
| Win+1 … Win+9 | 작업 표시줄/독의 n번째 앱 열기 또는 전환 | `delay-dock-entry-N.desktop` |
| Ctrl+Shift+Esc | 작업 관리자 | `org.delayos.TaskManager.desktop` |
| Ctrl+Alt+T | 터미널 | `org.delayos.Terminal.desktop` |
| Win+L | 잠금 | KDE (ksmserver) |
| Ctrl+Alt+Del | 세션 화면: 잠금, 로그아웃, 다시 시작, 시스템 종료 | KDE (ksmserver "Log Out") |
| Win+P | 디스플레이 모드 (복제, 확장 …) | KDE (kscreen OSD) |
| Win+Pause | 설정 › 정보 (PC 사양) | `org.delayos.about.desktop` |
| Win+U | 설정 › 접근성 | `org.delayos.accessibility.desktop` |
| Win+Alt+K | 마이크 켜기·끄기 | plasma-pa |
| Ctrl+Esc | 시작 (Win 키와 같음) | plasmashell |
| Alt+Space | 창 메뉴 (복원, 이동, 크기, 최소화, 최대화, 닫기) | KWin |
| Win+Alt+↑ / Win+Alt+↓ | 창을 화면 위쪽 / 아래쪽 절반에 붙이기 | KWin |
| Win+, | 바탕 화면 잠깐 보기 (Win+D처럼 다시 누르면 돌아옴) | KWin |
| Win+Alt+PrtScn | 활성 창 스크린샷 | Spectacle |
| Win+Alt+R | 화면 녹화 시작·중지 | Spectacle |

## 창

| 키 | 동작 | 설정 위치 |
|---|---|---|
| Win+Tab | 작업 보기 | KWin Overview |
| Alt+Tab, Alt+Shift+Tab | 창 전환 | KWin |
| Alt+F4 | 창 닫기 | KWin |
| Win+← / Win+→ | 화면 왼쪽/오른쪽 절반에 맞추기 | KWin 빠른 타일 |
| Win+↑ | 최대화 | KWin |
| Win+Shift+↑ | 세로로 최대화 (위아래로 늘리기) | KWin |
| Win+↓ | 최대화·맞춘 창은 복원, 복원된 창은 최소화 | KWin 스크립트 `delayos_windowkeys` |
| Win+Shift+← / → | 창을 다른 모니터로 옮기기 | KWin |
| Win+M, Win+Shift+M | 모든 창 최소화, 다시 열기 | `delayos_windowkeys` |
| Win+Home | 활성 창 말고 모두 최소화 | `delayos_windowkeys` |
| Win+D | 바탕 화면 보기 | KWin |
| Win+Z | 창 타일 레이아웃 편집 (KWin 타일 편집기, 스냅 레이아웃에 가장 가까운 기능) | KWin |
| Win+Ctrl+T | 항상 위에 표시 | KWin |
| Win+Plus, Win+Minus, Win+Esc | 돋보기: 확대, 축소, 원래대로 (Win+0도) | KWin 확대 효과 |

## 가상 데스크톱

| 키 | 동작 | 설정 위치 |
|---|---|---|
| Win+Ctrl+D | 새 데스크톱 (그 데스크톱으로 전환) | `delayos_windowkeys` |
| Win+Ctrl+F4 | 현재 데스크톱 닫기 (창은 옆 데스크톱으로) | `delayos_windowkeys` |
| Win+Ctrl+← / → | 데스크톱 전환 | KWin |

## 캡처와 입력

| 키 | 동작 | 설정 위치 |
|---|---|---|
| Win+Shift+S, PrtScn | 캡처 도구: 영역, 창, 전체 화면 캡처 | `org.delayos.Snip.desktop` |
| Win+PrtScn | 전체 화면을 사진 › 스크린샷 폴더에 바로 저장 | `delay-screenshot-full` |
| 한/영, 오른쪽 Alt, Win+Space, Ctrl+Space | 한/영 전환 | fcitx5 트리거 키 (`~/.config/fcitx5/config`) |

## 게임

| 키 | 동작 | 설정 위치 |
|---|---|---|
| Win+G | 게임 모드 켜기/끄기 (Android 게임 중에는 게임 컨트롤 켜기/끄기) | `delay-game-key` |
| Win+Shift+G | Android 게임 컨트롤 편집 | `delay-gamecontrols --edit` |
| F12 | Android 게임 컨트롤 켜기/끄기 (Android 실행 중에만) | `delay-game-key controls` |
| Alt | 게임 컨트롤이 켜져 있을 때: 마우스 풀기/다시 잡기 (마우스 조준이 있는 배치) | `delay-gamecontrols-input` |

## 대응하지 않은 키

- **Win+T**(작업 표시줄 항목 순환), **Win+B**(트레이로 포커스): DelayOS 작업 표시줄에 아직 키보드 포커스 모드가 없습니다.
- **Win+K**(캐스트), **Win+Ctrl+Enter**(내레이터): DelayOS에 캐스트와 화면 읽기 기능이 없습니다.
- **Win+W**(위젯): 위젯 보드가 없어 아무 동작도 하지 않습니다(예전에는 작업 보기).

## 기존 사용자의 변경

업데이트 후 첫 로그인에서 한 번 옮겨집니다(`/etc/xdg/plasma-workspace/env/delay-windowkeys.sh`, 표시
`~/.config/delayosrc`의 `win11keys=1`; 명령 표시줄은 Plasma 업데이트 스크립트 `delayos-win11-keys.js`).
예전 기본값 그대로인 키만 바뀌고, 사용자가 바꾼 키는 그대로입니다.

| 예전 | 지금 |
|---|---|
| Meta+Space: 명령 표시줄 | Win+S (Win+Space는 한/영 전환) |
| Meta+W: 작업 보기 (Meta+Tab과 함께) | 없음 |
| F11: KWin 전체 화면 | 없음 (F11은 앱이 직접 처리) |
| Ctrl+F1 … Ctrl+F4: 데스크톱 1–4로 이동 | 없음 (앱에서 Ctrl+F4는 탭·문서 닫기) |
| Meta+Q: KDE 활동 | 검색 |
| Meta+T: KWin 타일 편집기 | Win+Z |
| Meta+Print: Spectacle 창 캡처 | 전체 화면 스크린샷 저장 |
| Meta+Esc: KDE 시스템 모니터 | 돋보기 끄기 |
