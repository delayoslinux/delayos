# DelayOS 발로란트 실행기

Windows 11에서 WSLg로 여는 작은 Linux 앱입니다. PC는 Windows로 부팅되어 있어야 합니다. 별도로 설치된 Windows용 Riot 클라이언트와 게임이 필요합니다. DelayOS ISO로 직접 부팅한 상태에서는 실행되지 않습니다.

## 사용

- Windows 시작 메뉴에서 **DelayOS 게임**을 열면 클라이언트 서명 확인 후 **플레이**를 누를 수 있습니다. Enter로 실행하고 Esc로 닫습니다.
- **DelayOS 발로란트 바로 실행**은 같은 검사를 거쳐 중간 창 없이 Windows의 Riot 클라이언트에 실행을 요청합니다.
- WSL 사용자 메뉴에 등록한 경우 **발로란트 (Windows)**도 바로 실행합니다.
- 로그인, 업데이트, Vanguard 상태와 게임 입장 여부는 Riot 클라이언트에서 확인하세요. 실행 요청이 전달되면 이 실행기는 종료됩니다.

## 동작 범위

Linux 프로그램은 WSL 상호 운용 기능이 활성화돼 있는지 확인합니다. Windows 도우미는 공용 시작 메뉴의 `Riot Games\VALORANT.lnk`에서 대상과 인자를 읽습니다. 대상 파일명, 두 실행 인자, Windows가 확인한 서명 및 발행자가 예상과 일치할 때만 그 클라이언트에 실행을 요청합니다. 서명 검증은 Windows가 로컬에 보유한 신뢰 정보를 사용합니다. 아이콘은 PC에 설치된 게임에서 읽습니다.

서명 확인 결과는 게임 호환성이나 계정 안전에 대한 보증이 아닙니다. Riot의 개별 승인을 받은 앱이 아닙니다. Vanguard에 개입하거나 게임 메모리와 입력을 다루지 않습니다. Windows 로그인 정보, 예약 작업, 부팅 순서, 게임 파일과 보안 설정을 변경하지 않습니다.

[Riot의 PC 요구 사항](https://support.riotgames.com/en-us/valorant/support-tools/minimum-recommended-pc-specs) · [Riot의 외부 앱 정책](https://support.riotgames.com/en-us/riot/events/third-party-applications) · [Microsoft의 WSL 상호 운용 설명](https://learn.microsoft.com/ko-kr/windows/wsl/filesystems)

## 다른 PC에서 사용

x86-64 Windows 11, WSL 2와 WSLg, GTK 3가 설치된 최신 Arch Linux WSL 환경에서 빌드했습니다. 이식성이 필요한 경우 해당 환경에서 소스를 빌드하세요. Windows 드라이브의 일반 폴더에 압축을 풀고 WSL에서 그 폴더로 이동합니다.

```sh
./delay-valorant --check
./delay-valorant --ko
```

첫 명령은 연결과 서명만 검사합니다. 두 번째 명령은 한국어 창을 엽니다. 영어 창은 `--en`으로 엽니다. `--play`는 실제 실행 요청이므로 시험에 쓰지 마세요.

시작 메뉴 등록은 선택 사항입니다. Windows에서 신뢰할 수 있는 소스와 빌드 결과를 검토한 뒤 로컬 스크립트를 허용하는 PowerShell 7에서 `./Install.ps1 -Distro archlinux`를 실행합니다. 배포판 이름이 다르면 `wsl -l` 결과에 맞춥니다. 기존 설치가 있으면 덮어쓰지 않습니다. 정책이 스크립트를 막으면 위 WSL 명령을 사용하세요. 선택적으로 WSL에서 `bash desktop-entry.sh "/mnt/c/Users/<사용자>/AppData/Local/DelayOS/Valorant/delay-valorant"`를 실행하면 해당 계정의 Linux 메뉴에도 등록됩니다.

## 빌드와 검사

필요한 패키지는 GCC, GTK 3 개발 파일, pkgconf, make, mingw-w64-gcc입니다. 시험에는 Python 3, Xvfb, xauth, xdotool, 테스트할 PC의 공식 바로가기가 필요합니다. Windows에서 접근 가능한 WSL 마운트 경로에서 실행하세요.

```sh
make -B delay-valorant riot-host.exe
make check
```

저장소에서 가져온 경우 최초 `make check` 또는 `make`가 같은 저장소의 DelayOS 로고와 DelayOrbit 배경을 복사합니다. 소스 패키지에는 해당 파일이 포함됩니다.

검사 중 실제 Windows 도우미에는 확인 요청만 보냅니다. 버튼과 직접 실행 경로는 Windows 앱을 여는 함수를 제외하고 빌드한 시험용 프로그램으로 검증합니다. 게임 실행, Vanguard 통과, 매치 접속은 이 검사의 범위에 포함되지 않습니다.

## 제거

시작 메뉴의 `DelayOS 게임`과 `DelayOS 발로란트 바로 실행` 바로가기를 지우고 `%LOCALAPPDATA%\DelayOS\Valorant` 폴더만 삭제하세요. WSL 메뉴에 등록했다면 `~/.local/share/applications/org.delayos.Valorant.desktop`을 지우세요. 기존 Riot 바로가기와 앱은 그대로 유지됩니다.
