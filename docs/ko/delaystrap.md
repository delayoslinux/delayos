# DelayStrap: Roblox 실행기

DelayStrap(`delaystrap`, 앱 ID `org.delayos.delaystrap`, 시작 메뉴 › 게임 "DelayStrap · 로블록스 실행기")은
DelayOS가 직접 만든 Roblox 실행기입니다. Roblox 자체는 **Sober**가 실행합니다. Bloxstrap/Voidstrap에서는 화면
구성 아이디어만 참고했고 코드는 새로 작성했습니다.

## 설치와 제거

DelayStrap은 DelayOS 이미지에 들어 있지 않습니다(2026.12.07부터). `[delayos]` 저장소의 `delayos-delaystrap` 패키지입니다.

- 설치: 딜레이스토어 › "DelayStrap"(또는 "Roblox") 검색 › 설치. 그다음 열기, 또는 시작 메뉴.
- 제거: 같은 페이지 › 제거. 패키지와 roblox:// 링크 연결, 시작 메뉴 항목이 사라지고 `~/.config`의 설정은 남습니다.
- DelayStrap이 없으면 스토어 게임 페이지의 Roblox 항목은 Sober를 직접 설치하고 실행합니다.
- 2026.12.06.1로 설치한 PC는 업데이트하면 DelayStrap이 사라집니다(`delayos-apps`에 더 이상 들어 있지 않습니다). 스토어에서 다시 설치하면 설정은 그대로입니다.

## Sober (제3자, 독점 소프트웨어)

| 항목 | 내용 | 출처 |
|---|---|---|
| 무엇 | Roblox의 Android 앱을 Linux에서 그대로 실행하는 런타임(VinegarHQ 제작) | https://sober.vinegarhq.org/ |
| 라이선스 | 소스 비공개, 독점. Flathub 표시 "Proprietary", 설치된 metainfo `project_license` = `LicenseRef-proprietary=https://sober.vinegarhq.org/notice.txt` (VM에서 확인) | Flathub, VM |
| 사용 허락 | "limited … license to use Sober solely for executing … Roblox on your personal machine" | https://sober.vinegarhq.org/notice.txt (2026-03-25) |
| 재배포 | 배포, 재포장(repackage), 수정, 역공학 금지 | 같은 notice.txt |
| 배포 경로 | Flathub `org.vinegarhq.Sober`, x86_64만, 런타임 `org.gnome.Platform` 51, 버전 1.8.0 | flathub.org, github.com/flathub/org.vinegarhq.Sober |

따라서 DelayOS는 Sober를 ISO나 저장소에 **넣지 않습니다**. 사용자가 처음 플레이할 때 DelayStrap이 Flathub에서
시스템 설치로 내려받습니다(Store와 같은 libflatpak 설치기, 진행률 표시, 처음 약 1.7 GB). 약관 동의는 Sober가 첫 실행 때
직접 묻습니다. Windows용 Roblox는 Hyperion 안티치트 때문에 Wine으로 실행되지 않으므로 다루지 않습니다.

## 파일

| 파일 | 역할 |
|---|---|
| `/usr/share/delayos/apps/delaystrap/launch` (← `launch.c`) | 플레이 경로(C). 바탕 화면 항목, roblox:// 링크, 창의 플레이 버튼, Store가 씁니다. `delay-cache-build`가 설치된 시스템에서 정적 바이너리로 컴파일하고, 컴파일러가 없으면 `/usr/bin/delaystrap`으로의 링크가 됩니다 |
| `/usr/bin/delaystrap` | 같은 동작의 bash 판(명령줄, 대체 경로) |
| `/usr/bin/delay-strap` | 창(PySide6 + QML, prefork 서버로 빠르게 시작) |
| `/usr/share/delayos/apps/delaystrap/dsback.py` | Sober 설정 파일, 실행 옵션, 바로 가기, 게임 목록 |
| `/usr/share/delayos/apps/delaystrap/qml/` | 화면: 설정 마법사와 홈, 연동 기능, 배포, 외관, FastFlag 설정/편집기, 확장 기능, 관리자, 설정, 바로 가기, 뉴스, 정보 |
| `/usr/share/applications/org.delayos.delaystrap.desktop` | 시작 메뉴(게임), `x-scheme-handler/roblox`, `roblox-player` |
| `/etc/xdg/mimeapps.list` | 두 스킴의 기본 앱 = DelayStrap. Sober의 desktop 파일도 같은 스킴을 등록하지만(VM에서 확인) 기본 앱 지정이 이깁니다 |
| `~/.config/delaystrap/` | `launch.conf`(실행 옵션), `ui.json`(창), `games.json`, `with.list`(함께 실행할 명령), `preset.done` |

## 플레이 경로

`launch --play [URI]` 또는 `launch roblox://…`(창은 열리지 않음):

1. Sober 설치 확인: `stat` 두 번(시스템, 사용자 설치). 없으면 창이 열려 설치 후 바로 그 링크로 시작합니다.
2. 처음 한 번(`preset.done` 없음, Sober가 자기 config.json을 만든 뒤): 프리셋을 아직 아무도 정하지 않은 항목에만
   적용합니다. 하드웨어 등급(`/run/delay/hwtier`)이 low/potato면 저사양 프리셋, 아니면 저지연 프리셋.
3. `launch.conf` 한 번 읽기, 환경 설정, `prctl(PR_SET_TIMERSLACK, 1)`, `execv(flatpak run org.vinegarhq.Sober URI)`.

delay-game에서 Flatpak에 해당하는 것만 가져왔습니다.

- **GameMode**: Sober가 GameMode 포털로 실제 게임 프로세스를 직접 등록합니다(config `enable_gamemode`, 모든 프리셋에서 켬).
  그러면 gamemoded가 DelayOS 훅(`delay-gamemode hook-start`: 성능 전원, LAVD, X3D V-Cache 코어 우선, 코어 고정, 우선순위)을
  실행합니다. `gamemoderun flatpak run …`은 flatpak 프로세스만 등록하고 LD_PRELOAD는 샌드박스 안에 들어가지 않으므로 쓰지 않습니다.
- **수직 동기화 끔**: `MESA_VK_WSI_PRESENT_MODE=immediate`, `vblank_mode=0`, `__GL_SYNC_TO_VBLANK=0`. Flatpak이 이 변수들을
  샌드박스로 넘기는 것을 VM에서 확인했습니다(Sober 프로세스 environ, Mesa 경고 "vblank_mode overridden by environment").
  `vsync=1` 또는 `DELAY_PRESENT_MODE=fifo`면 켜 둡니다. NVIDIA: `__GL_MaxFramesAllowed`(기본 1), 스레드 최적화 선택.
- **타이머 지연 1 ns**: Sober 프로세스에서 `timerslack_ns=1` 확인.
- 선택: gamescope 전체 화면(즉시 플립, 출력 크기 = 첫 연결 모니터의 기본 해상도; 지정하지 않으면 gamescope가 1280×720으로 열어 Roblox가 720p로 그려졌음), CPU 코어 제한(`taskset`, GameMode의 코어 고정이 게임 프로세스에서는 우선),
  메모리 제한(`systemd-run --user --scope -p MemoryMax=`), 실행 중인 Sober 종료, 함께 실행할 명령.
- 넣지 않음: Proton/DXVK/VKD3D/SDL 변수(Sober와 무관), MangoHud(호스트 레이어가 샌드박스에 보이지 않음).

## Sober 설정 파일

`~/.var/app/org.vinegarhq.Sober/config/sober/config.json`. Sober가 만든 파일은 맨 위에 `//` 주석 줄이 있는 JSON입니다(VM에서
확인). DelayStrap은

- 주석 머리글을 그대로 두고, 모르는 키도 그대로 둡니다.
- 쓰기 전에 `config.json.delayos-bak`(직전 상태)을 만들고, 처음 원본은 `config.json.delayos-orig`로 한 번만 보관합니다.
- 임시 파일에 쓰고 fsync 후 rename합니다. 읽을 수 없는 파일(깨진 JSON)에는 절대 쓰지 않고 화면에 알립니다.
- 동시에 두 번 쓰지 않습니다(스레드 잠금).

설정 화면은 문서화된 키를 모두 다룹니다: `use_opengl`(렌더러), `graphics_optimization_mode`, `enable_gamemode`, `enable_hidpi`,
`server_location_indicator_enabled`, `close_on_leave`, `allow_gamepad_permission`, `use_console_experience`,
`enable_mobile_home_screen`, `touch_mode`, `discord_rpc_enabled`, `discord_rpc_show_join_button`, `use_libsecret`, `fflags`.
(문서: https://vinegarhq.org/Sober/Configuration/ . 문서의 `close_on_leave` 기본값은 true지만 Sober 1.8.0이 만든 파일은 false.)

### 프리셋

| 프리셋 | Sober | FastFlag | 실행 옵션 |
|---|---|---|---|
| 저지연 (기본) | Vulkan, 그래픽 최적화 = 성능, GameMode | MSAA 1x, 풀 거리 0 | 수직 동기화 끔 |
| 균형 | Vulkan, 균형, GameMode | (프리셋 플래그 제거) | 수직 동기화 끔 |
| 고화질 | Vulkan, 품질, GameMode | MSAA 4x | 수직 동기화 켬 |
| 저사양 | 성능, GameMode; `hwtier.env`의 `VULKAN=0` 또는 `RENDER=software`면 OpenGL | MSAA 1x, 풀 0, 품질 단계 1, 텍스처 0, CSG LOD 0, 복셀 조명 끔 | 메모리 제한 = RAM의 절반(최소 2 GB) |

### FastFlag

2025년 9월부터 Roblox는 허용 목록에 있는 플래그만 읽습니다(https://devforum.roblox.com/t/allowlist-for-local-client-configuration-via-fast-flags/3966569,
Sober 문서도 같은 목록). FastFlag 설정 화면은 이 목록 중 Sober에서 의미가 있는 것만 보여 주고(Alt+Enter, DPI, D3D11 제외),
편집기도 이 목록의 플래그만 넣을 수 있고, 저장할 때 목록에 없는 이름은 config.json에서 지웁니다(가져오기도 같음). FPS 해제(`DFIntTaskSchedulerTargetFps`), 모션 블러,
프레임 생성, 원격 분석 차단은 목록에 없어 넣을 수 없습니다. FPS 제한은 Roblox 게임 안의 "최대 프레임 속도"로 정합니다.

## 없앤 기능 (2026년 12월)

Roblox가 2026년 12월 11일 서드파티 앱·실행기 규칙을 다시 알렸습니다
(https://devforum.roblox.com/t/a-reminder-about-third-party-apps-launchers-and-extensions/5027773).
이 규칙은 앱 파일이나 에셋 바꾸기(커서, 글꼴 등)를 허용하지 않고, 로컬 설정은 허용 목록에 있는 성능 설정만 허용합니다.
그래서 DelayStrap 1.1에서 다음을 없앴습니다.

- **모드**(Sober `asset_overlay`로 커서·사망 효과음 바꾸기): 업데이트 후 처음 실행할 때, DelayStrap이 넣었던 파일만 한 번 지웁니다
  (`mods.json`에 기록된 커서 두 파일과 `content/sounds/ouch.ogg`, 그 뒤에 바뀌지 않은 것만). 사용자가 직접 넣은 다른 파일은 그대로 둡니다.
- **Roblox 설정 · FPS**(GlobalBasicSettings_13.xml 직접 편집): 최대 프레임 속도, 소리, 마우스 감도는 Roblox 게임 안의 설정에서 바꿉니다.
  예전에 만든 백업(`.delayos-orig`, `.delayos-bak`)은 지우지 않습니다.
- **FastFlag 편집기의 직접 입력**: 허용 목록의 플래그만 고를 수 있습니다.

## 하지 않는 것과 이유

| 기능 (Voidstrap 등) | 이유 |
|---|---|
| Roblox Studio, Rojo 연동 | Sober는 Studio를 지원하지 않음(FAQ: Studio는 Vinegar). 확장 기능에 링크만 |
| 배포 채널, 다운로드 서버, 설치 경로 | Sober가 APK와 위치를 직접 관리 |
| 여러 개 동시 실행 | Roblox가 금지(Sober FAQ) |
| 클래식 클라이언트, VNG | 저작권·Windows 바이너리 |
| Asset Warp 프록시와 루트 인증서, 이름·상태 위장, 에셋 제거 | 보안 위험, 계정 제재 위험 |
| Fleasion, SwiftTunnel, RiShade/ReShade | 약관 위반 위험, 유료/Windows 전용 |
| 서버 고르기(Matchmaker), 계정 전환, 아바타 카탈로그, 최근 게임 | Roblox 웹 API와 로그인 쿠키(.ROBLOSECURITY)가 필요. 쿠키를 다루지 않습니다 |
| Snap Tap(SOCD) | uinput 입력 재매핑 데몬이 필요하고 안티치트가 문제 삼을 수 있음 |
| 포커스 없을 때 음소거, 헤드셋 음량, 음악 플레이어, 게임 기록, 활동 추적 | 상주 감시 프로세스가 필요(게임 중 CPU 0% 원칙). Sober 로그 형식이 문서화되어 있지 않음 |
| Roblox 전역 설정(GlobalBasicSettings_13.xml) 편집, 커서·효과음 모드, GameBanana 모드 팩 | Roblox 서드파티 앱 규칙(2026-12-11). 위 "없앤 기능" 참고 |
| 오버레이(크로스헤어, 시계, 색 필터, 프레임 생성) | 아직 없음. 프레임 생성은 지연 목표에 반하므로 넣지 않습니다 |
| 창 배경 효과(Mica/Acrylic) | Windows 전용. DelayOS 강조색과 밝게/어둡게를 따릅니다 |

## 약한 PC

`/run/delay/hwtier`(potato/low/mid/high, 없으면 high)가 low/potato면: 배경 효과(눈, 그러데이션, 이미지)와 부드러운 스크롤을 끄고,
첫 실행 프리셋을 저사양으로 고릅니다. 게임 중에는 DelayStrap 창이 닫혀 있습니다(플레이 후 닫기 기본 켬).

## 측정 (VMware VM, Ryzen 호스트, 4 vCPU, 측정 방법은 아래)

| 항목 | 전 | 후 |
|---|---|---|
| 플레이 → `execv(flatpak)`, 우리 쪽 (bash 판, `true` 대비 추가 벽시계 시간) | 881 µs | — |
| 같은 경로, C 판(동적 링크) 프로세스 CPU 시간 | — | 420–440 µs (빈 C 프로그램 382 µs) |
| 같은 경로, C 판(정적 링크) 프로세스 CPU 시간 | — | 299–313 µs (빈 정적 프로그램 280–292 µs) → **우리 코드 약 7–30 µs** |
| 창 첫 프레임 (prefork 없음, .qmlc 없음) | 320–334 ms | — |
| 창 첫 프레임 (prefork, .qmlc) | — | 225–262 ms |
| 창 첫 프레임 (+ 첫 페이지를 첫 프레임 뒤에 만들기, 검색 목록 지연 생성) | — | **201–212 ms** |
| 같은 VM의 빈 QML 창 (참고) | 194–200 ms (prefork 없음) | |
| 창 RSS (공유 라이브러리 포함 / 익명) | 257 MB / 82 MB | 215 MB / 79 MB |
| 게임 중 DelayStrap CPU | 0 % (창이 닫힘, 상주 프로세스 없음) | |

방법: 플레이 경로는 `DELAYSTRAP_DRYRUN=cpu launch --play`가 exec 직전 `CLOCK_PROCESS_CPUTIME_ID`를 출력(1000회 평균).
같은 커널의 exec 비용(빈 프로그램)이 대부분이고, 0.1 ms 아래로 내려갈 수 있는 것은 우리 코드 부분뿐입니다. 첫 프레임은
`DELAYSTRAP_TIME=1`이 첫 `frameSwapped`의 시각을 출력(실행 직전 시각 대비). VMware의 가상 GPU에서는 빈 창도 75 ms가 걸립니다.
약한 PC 측정(2 vCPU, 3 GB, 3D 가속 없음)은 아래 표.

### 약한 PC (같은 VM을 2 vCPU, 3 GB RAM, 3D 가속 없음으로: 소프트웨어 렌더링, hwtier=potato)

| 항목 | 전 (.qmlc 없음, 첫 실행) | 후 (.qmlc) |
|---|---|---|
| 창 첫 프레임 | 604 ms (첫 실행), 이후 282–292 ms | 265–297 ms |
| RSS (공유 포함 / 익명) | 139 MB / 40 MB | 141 MB / 40 MB |
| 창이 열려 있을 때 CPU | | 0.0 % (타이머·폴링 없음) |

3 GB 미만 PC에서는 prefork 서버가 시작되지 않으므로(apps/common/prefork.py) 첫 프레임 시간은 Python + Qt 시작이 대부분입니다.
배경 효과는 low/potato에서 설정과 관계없이 만들어지지 않습니다(스크린숏으로 확인). 페이지 전환 시간은 정밀하게 재지 못했습니다(미측정).
