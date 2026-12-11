# 게임 성능: CPU 맞춤 패키지, Proton, X3D, GPU 드라이버, 게이밍 모드

같은 PC에서 Windows와 같거나 더 높은 프레임을 내기 위한 구성입니다. 측정 방법은 [benchmark.md](benchmark.md)에 있습니다.

| 기능 | 파일 | 언제 동작하나 |
|---|---|---|
| CPU 맞춤 패키지와 커널 | `/usr/local/bin/delay-cpu-opt`, `delay-cpu-opt.service` | 설치할 때(네트워크가 있으면), 없으면 첫 부팅 때, 그리고 드라이버 앱 |
| Proton 기본 도구 | `/usr/bin/delay-steam-compat`, `/etc/xdg/autostart/org.delayos.Session.desktop` | 로그인할 때마다 셸이 판단(`delay-steam-compat-session`, Proton/Steam 패키지·도구 폴더·`config.vdf`가 바뀌었을 때만 Python, 14.6 of system-optimization.md) |
| Ryzen X3D | `/usr/lib/udev/rules.d/62-delay-x3d.rules`, `delay-gamemode-root` | 부팅할 때, 게이밍 모드 |
| GPU 드라이버 | `/usr/local/bin/delay-gpu-setup`, 드라이버 앱 | 설치할 때, CPU 맞춤 패키지를 켠 뒤, 드라이버 앱 |
| 게임 모드 | `/usr/local/bin/delay-gamemode`, `delay-gamemode-root`, `/usr/bin/delay-game` | 제어 센터 스위치(Win+G), GameMode 훅 |
| 벤치마크 | `/usr/bin/delay-bench` | 직접 실행 |

## 1. CPU 맞춤 패키지 (`delay-cpu-opt`)

**소스는 두 가지입니다.** 기본은 DelayOS 자체 저장소이고, CachyOS 저장소는 `--source cachyos`로 고르는 선택 사항입니다.

| | `--source delayos` (기본) | `--source cachyos` |
|---|---|---|
| 저장소 | `[delayos-v3]` / `[delayos-v4]` / `[delayos-znver4]` | `[cachyos-v3]` 등 CachyOS 저장소 |
| 범위 | 선별한 핵심 패키지(Mesa, Qt, KWin, PipeWire, FFmpeg, zstd, Python 등)와 `linux-delayos-<수준>` | Arch 패키지 대부분 |
| 내려받는 양 | 수백 MB | 약 2GB |
| 서명 | DelayOS 저장소 키(`delayos-keyring`) | CachyOS 키 |
| Proton | `proton-delayos`(저장소에 있을 때) | `proton-cachyos-slr` |
| 커널 | `linux-delayos-v3` / `-v4` / `-znver4` | `linux-cachyos` |

DelayOS 소스에서는 CPU가 지원하는 수준의 저장소가 게시되어 있는지 먼저 확인하고, 없으면 한 단계씩 내려갑니다(znver4 → v4 → v3). 게시된 수준이 하나도 없으면 아무것도 바꾸지 않습니다(종료 코드 3). 저장소를 만들고 게시하는 방법, 재빌드 목록과 업데이트 정책은 [packaging.md](packaging.md)에 있습니다. 설치 프로그램에서 CachyOS 소스를 쓰려면 `delayos.cpuopt.source=cachyos` 커널 옵션으로 부팅합니다.

아래 순서는 `--source cachyos`의 동작입니다. DelayOS 소스는 2~3단계가 없고(키와 미러 목록이 `delayos-keyring`, `delayos-mirrorlist` 패키지로 이미 설치되어 있음) 4단계의 블록이 `[delayos-<수준>]` 하나입니다.

Arch 패키지는 모든 x86-64 CPU에서 돌도록 빌드됩니다. CachyOS는 같은 패키지를 x86-64-v3(AVX2), x86-64-v4(AVX-512), Zen 4/5(znver4)용으로 다시 빌드해 저장소로 제공합니다. `delay-cpu-opt`는 CachyOS의 `cachyos-repo.sh`와 같은 순서로 이 저장소를 켭니다.

1. CPU 수준 확인: `/lib/ld-linux-x86-64.so.2 --help`가 `x86-64-v3 (supported, searched)`라고 답하는 수준만 사용합니다. AMD family 25·26이면서 v4를 지원하면 znver4입니다. v3를 지원하지 않는 CPU에서는 아무것도 바꾸지 않습니다(종료 코드 3).
2. CachyOS 서명 키(`882DCFE48E2051D48E2562ABF3B607488DB35A47`)를 `pacman-key`로 등록하고 로컬 서명합니다. 키는 이미지에 들어 있는 `/usr/share/delayos/trust/cachyos.asc`에서 읽고, 없으면 키 서버에서 받은 뒤 지문이 정확히 같은지 확인합니다.
3. `[cachyos]` 저장소에서 `cachyos-keyring`, `cachyos-mirrorlist`, `cachyos-v3-mirrorlist`, `cachyos-v4-mirrorlist`를 설치합니다.
4. `/etc/pacman.conf`의 첫 저장소 위에 블록을 넣습니다(표시 줄 사이, 원본은 `/etc/pacman.conf.delay-bak`).
   - v3: `[cachyos-v3] [cachyos-core-v3] [cachyos-extra-v3] [cachyos]`
   - v4: `[cachyos-v4] [cachyos-core-v4] [cachyos-extra-v4] [cachyos]`
   - znver4: `[cachyos-znver4] [cachyos-core-znver4] [cachyos-extra-znver4] [cachyos]`
   - `Architecture = x86_64 x86_64_v3 [x86_64_v4]`: Arch의 pacman은 `auto`를 x86_64로만 풀기 때문에 직접 적습니다. 업그레이드 뒤에는 CachyOS의 pacman이 설치되며 이 줄을 그대로 이해합니다.
   - `[multilib]`이 꺼져 있으면 켭니다.
5. `pacman -Syuw`(내려받기)와 `pacman -Su`(설치)를 나눠 실행합니다. 설치 중에는 종료·절전을 막고 SIGTERM을 무시합니다.
6. `proton-cachyos-slr`을 설치하고 `delay-gpu-setup`을 다시 실행합니다.

중간에 실패하면 `pacman.conf`를 원본으로 되돌립니다. pacman이 트랜잭션을 시작하기 전에 멈춘 경우 시스템은 그대로입니다.

**설치할 때:** `delay-postinstall`이 `delay-cpu-opt enable --install-time`을 부릅니다. 네트워크가 없거나 실패하면 `/var/lib/delay/cpu-opt/pending`만 남기고 설치는 정상으로 끝납니다. 그 뒤 네트워크가 있는 첫 부팅에서 `delay-cpu-opt.service`가 적용하고 알림을 띄웁니다. 한 번 시도해서 실패하면 다시 시도하지 않습니다(드라이버 앱에서 켤 수 있음). 설치 프로그램을 `delayos.cpuopt=off` 커널 옵션으로 부팅하면 이 단계를 건너뜁니다. `delayos.cpuopt=kernel`이면 커널까지 설치합니다.

**직접 켜고 끄기:** 드라이버 앱 > 성능 최적화 > CPU 맞춤 패키지, 또는

```bash
sudo delay-cpu-opt status
sudo delay-cpu-opt enable
sudo delay-cpu-opt disable      # 되돌리기
```

**되돌리기(`disable`)가 하는 일:**

1. `linux-cachyos`를 제거하고 GRUB 기본값을 `linux-delayos`로 돌립니다.
2. 저장소 블록을 지우고 `Architecture = auto`로 되돌린 뒤 `pacman -Sy`.
3. Arch의 pacman을 먼저 다시 설치합니다. CachyOS의 pacman은 로컬 DB에 `%INSTALLED_DB%` 항목을 남기는데, Arch의 pacman은 그런 패키지마다 경고를 내기 때문입니다.
4. CachyOS가 빌드한 패키지(아키텍처가 `x86_64_v3/v4`이거나 Packager가 CachyOS) 가운데 Arch 저장소에 있는 것을 한 번의 트랜잭션으로 Arch 빌드로 다시 설치합니다. 약 2GB를 받습니다. `pacman -Syuu`는 쓰지 않습니다. DelayOS가 직접 빌드한 패키지(`pahole` 등)까지 내려 버리기 때문입니다.
5. 키링과 미러 목록을 제거하고, 남은 `%INSTALLED_DB%` 항목을 지웁니다.

Arch에 없는 패키지(예: `proton-cachyos-slr`)는 남겨 두고 이름을 알려 줍니다. 중간에 끊겨도 `disable`을 다시 실행하면 이어서 진행합니다.

수동으로 되돌려야 할 때: `/etc/pacman.conf`에서 `# >>> DelayOS CPU-optimized repositories`와 `# <<<` 사이를 지우고 `Architecture = auto`로 바꾼 뒤 `sudo delay-cpu-opt disable`을 실행합니다.

### CPU 맞춤 커널

기본 소스(DelayOS)에서는 `delay-cpu-opt kernel install`이 켜져 있는 수준의 `linux-delayos-v3` / `-v4` / `-znver4`를 그 수준 저장소에서 설치합니다. `linux-delayos`와 같은 PKGBUILD를 수준별로 컴파일한 것이고 저장소로 업데이트됩니다([packaging.md](packaging.md)). 아래 표는 `--source cachyos`와 오프라인(ISO에 실린 `linux-delayos-v3`) 경로입니다. `linux-delayos`가 이제 `[delayos]` 저장소로 업데이트되므로, 표에 적힌 "`linux-delayos`는 설치 뒤 업데이트되지 않는다"는 이유는 `delayos-keyring` 없이 만든 ISO에만 해당합니다.

두 가지 길이 있고, 둘 다 `linux-delayos`(모든 x86-64용)와 `linux-lts`를 GRUB 고급 옵션에 남깁니다.

| | `linux-cachyos` (기본 선택) | `linux-delayos-v3` |
|---|---|---|
| 출처 | CachyOS 최적화 저장소 | `DELAYOS_KERNEL_V3=1 sudo ./build.sh`로 ISO에 넣은 패키지 |
| CPU 수준 | v3 / v4 / znver4 저장소별 빌드 | x86-64-v3 |
| 업데이트 | `pacman -Syu`로 계속 받음 | 받지 못함(ISO에 든 버전 그대로) |
| 빌드 비용 | 없음 | 커널 컴파일 한 번 더(첫 커널과 비슷한 시간) |
| 쓰는 경우 | CPU 맞춤 패키지를 켠 PC | 저장소를 쓰지 않거나 오프라인인 PC |

`linux-cachyos`를 기본으로 고른 이유: `linux-delayos`는 로컬 저장소에서 설치되어 설치 뒤에는 업데이트되지 않지만, `linux-cachyos`는 같은 소스(우리 커널의 기반)에 수준별 빌드와 보안 업데이트가 계속 나옵니다. `linux-delayos-v3`는 같은 PKGBUILD에서 `_pkgsuffix`와 `_processor_opt` 두 값만 바꿔 만듭니다.

```bash
sudo delay-cpu-opt kernel install    # 저장소가 켜져 있으면 linux-cachyos, 아니면 ISO의 linux-delayos-v3
sudo delay-cpu-opt kernel remove
```

숨겨진 Windows용 Secure Boot 구성(`/etc/delayos/winsetup.conf`의 `SB='1'`)에서는 서명되지 않은 커널을 설치하지 않습니다. 커널을 CPU 수준에 맞춰도 게임 프레임 차이는 보통 1% 안팎입니다. 사용자 공간 패키지 쪽이 효과가 큽니다.

## 2. Proton

- 전체 에디션은 `[delayos]`의 `proton-delayos`(릴리스 2026.12.06.1에서는 11.0.20261015-2)를 설치합니다. `--source cachyos`를 쓰면 대신 `proton-cachyos-slr`이 설치됩니다. CachyOS 위키가 권장하는 Steam Linux Runtime 빌드로, 시스템 라이브러리 업데이트의 영향을 받지 않습니다. 켜지 않은 PC는 ProtonUp-Qt(ISO에 포함)로 GE-Proton을 설치합니다.
- `delay-steam-compat`가 로그인할 때 `~/.local/share/Steam/config/config.vdf`의 `InstallConfigStore > Software > Valve > Steam > CompatToolMapping > "0"`에 `name`(도구 이름), `config ""`, `priority "75"`를 씁니다. `"0"`은 "다른 모든 타이틀"의 기본 도구입니다. 우선순위: `proton-delayos`(DelayOS 빌드, [packaging.md](packaging.md)) → `proton-cachyos-slr` → `proton-cachyos` → 가장 최신 GE-Proton. 도구 이름은 각 도구의 `compatibilitytool.vdf`에서 읽습니다.
- Steam 언어: Linux용 Steam은 시스템 로캘을 보지 않고 `~/.steam/registry.vdf`의 `Registry > HKCU > Software > Valve > Steam > language`만 봅니다(없으면 영어). `delay-steam-compat`가 그 파일이 아직 없을 때(= 이 사용자가 Steam을 한 번도 실행하지 않았을 때) 데스크톱 언어에 맞는 값(`ko` → `koreana` 등 21개 로캘)을 한 번 써 둡니다. 파일이 이미 있으면 절대 건드리지 않습니다. VM에서 새 홈 폴더로 확인: 첫 실행의 로그인 창부터 한국어, Steam이 파일을 다시 쓴 뒤에도 `koreana` 유지.
- Steam을 망가뜨리지 않기 위한 규칙: Steam 실행 중에는 쓰지 않음, 이미 `"0"` 항목이 있으면 건드리지 않음(사용자 선택), 파일의 나머지는 그대로 두고 필요한 줄만 삽입, 원본은 `config.vdf.delay-bak`. 되돌리려면 Steam 설정 > 호환성에서 다른 도구를 고르면 됩니다.
- `steam_dev.cfg`가 없으면 `unShaderBackgroundProcessingThreads`를 코어 수의 3/4로 적어 셰이더 사전 처리를 빠르게 합니다. Steam의 셰이더 사전 캐싱 설정 자체는 바꾸지 않습니다(기본값 켬). CachyOS 위키는 Proton-CachyOS에서 사전 캐싱을 끄라고 권하므로, 게임 시작 전 "Vulkan 셰이더 처리"가 길면 Steam 설정 > 다운로드에서 끄면 됩니다.
- ntsync: 커널 모듈은 부팅 때 로드되고(`modules-load.d/delayos-ntsync.conf`) `/dev/ntsync`는 누구나 쓸 수 있습니다. Proton-CachyOS와 Proton 11은 기본으로 사용하고, GE-Proton 10을 위해 `PROTON_USE_NTSYNC=1`을 설정했습니다.
- 켜지 않은 것: `PROTON_ENABLE_WAYLAND`(실험적: Steam 오버레이와 일부 입력이 동작하지 않음), DXVK async 계열(공식 DXVK에 없고 안티치트 게임에서 위험, RADV는 GPL로 이미 같은 효과). 게임별로 시작 옵션에서 켤 수 있습니다.

### Proton 빌드 플래그 (2026-12-06, 2026-12-07 실측)

`proton-delayos`는 `-O3 -march=nocona -mtune=core-avx2`로 소스에서 빌드합니다(`packages/proton-delayos/build-proton.sh`의 `PROTON_FLAVOR=generic`, `PROTON_OPT=O3`). 모든 64비트 CPU에서 실행됩니다.

측정 방법:

- 테스트 VM g2: VMware, vCPU 4개, 8 GB, 호스트 Ryzen 9 9950X3D, 커널 7.3.7-4. 빌드마다 프리픽스를 따로 쓰고, Steam Linux Runtime 안에서 `umu-run`으로 실행했습니다.
- 5, 10, 10라운드씩 세 번 돌렸습니다. 한 라운드에 빌드마다 한 번씩 실행하고, 순서는 라운드마다 돌려 가며 바꿨습니다.
- 표는 마지막 실행(10라운드)의 중앙값을 우리의 첫 빌드(`-O2 -march=x86-64-v3 -mtune=generic`)와 비교한 값입니다. 낮을수록 좋습니다.
- 프로그램은 `packages/proton-delayos/tests`에 있습니다(`run-smoke.sh bench`).
- Vulkan은 lavapipe입니다(VM에 GPU가 없습니다). 그래서 D3D 행은 DXVK와 VKD3D-Proton의 CPU 쪽만 잽니다.

| 테스트 | `-O3` v3, `-mtune=generic` | `-O3` v3, `-mtune=core-avx2` | **`-O3` generic (배포)** | CachyOS 릴리스 |
|---|---|---|---|---|
| 문자열 (UTF-8/UTF-16 변환, 비교, 대문자) | −15.4% | −12.2% | **−13.2%** | −13.5% |
| 힙 (할당, 재할당, 해제) | −4.0% | −10.4% | **−6.6%** | −6.9% |
| C 런타임 (qsort, printf, strtod, memcpy) | +0.7% | +0.6% | **−1.5%** | −1.1% |
| C 런타임, 32비트 | −0.7% | −0.4% | **−2.9%** | −2.7% |
| 뮤텍스, 경합 없음 | −1.5% | −3.2% | **−2.3%** | −2.9% |
| WaitForMultipleObjects | −2.0% | −3.5% | **−3.3%** | −3.0% |
| D3D11, 프레임당 드로우 3000개 (노이즈: 2.1~2.9 ms) | +2.6% | +3.7% | **+1.4%** | −0.4% |

프로세스 시작, 레지스트리, GDI, .NET, D3D11 프레임은 모든 빌드가 ±2% 안이며 노이즈입니다. D3D12 드로우 테스트는 lavapipe에서 쓸 수 없습니다. 어느 빌드든 라운드마다 6~30 ms로 흔들립니다.

결정과 이유:

- **`-O2` 대신 `-O3`: 채택.** 문자열, 힙, 동기화 호출에서 이득이 납니다. DXVK, dxvk-nvapi, vkd3d, VKD3D-Proton은 원래 `-O3`였습니다(업스트림이 구성요소별로 지정).
- **`-march=x86-64-v3`: 뺌.** 업스트림 Makefile이 Wine에서 AVX를 끕니다(`-mno-avx -mno-avx2 -mno-avx512f`, Wine의 스택 정렬 때문). 그래서 v3로 얻는 것이 거의 없고, C 런타임 테스트는 오히려 느립니다. generic 빌드는 AVX2가 없는 CPU에서도 실행됩니다. `[delayos]`는 x86-64 저장소라서 v3 빌드를 넣으면 그런 CPU에서는 실행되지 않습니다.
- **Zen 5 빌드(`-O3 -march=znver5 -mtune=znver5`): 기본으로는 만들지 않음.** Zen 5 호스트에서 측정한 결과 힙 −8.6%이고 나머지는 generic 빌드와 같습니다. CPU 수준마다 290 MB 패키지를 하나 더 둘 만큼의 차이가 아닙니다. `repo-build.sh --level znver4 proton`(또는 `znver5`)으로는 여전히 만들 수 있습니다.
- **DXVK, dxvk-nvapi, VKD3D-Proton의 링크 타임 최적화(`PROTON_LTO=1`): 쓰지 않음.** `d3d12core.dll`이 6.3 MB에서 3.0 MB로 줄고 D3D12 장치 생성에서 죽습니다. DXVK는 LTO를 켜도 D3D11 테스트에서 빨라지지 않았습니다.
- **프로파일 기반 최적화(PGO): 쓰지 않음.** 프로파일은 실제 GPU에서 실제 게임으로 만들어야 합니다. lavapipe에서 돌린 합성 테스트로 만들면 엉뚱한 코드 경로에 맞춰지고, 소스만으로 같은 빌드를 다시 만들 수도 없게 됩니다.
- **패키지 압축: `zstd -19 --long=27`** (`[delayos]` 패키지, `tools/repo-common.sh`). Proton 안에는 거의 같은 DXVK 트리가 아카이브의 서로 먼 위치에 여러 벌 있는데, 128 MiB 창이 이를 찾아냅니다. 347 → 288 MB로 줄고, 트리를 푸는 시간도 3.7초에서 2.5초로 줄었습니다. `--ultra -22`는 5 MB를 더 줄이지만 푸는 시간이 3배라서 쓰지 않습니다. CachyOS 릴리스를 재포장한 패키지는 413 MB였습니다.

모든 빌드가 `run-smoke.sh smoke`를 통과합니다: 콘솔 프로그램(64비트, 32비트), D3D11과 D3D12 그림(빌드 간 동일, 체크섬 `32bb031a`), wine-mono의 .NET, winecfg.

### Proton: ntsync와 fsync (2026-12-07 실측)

기본값은 ntsync 그대로입니다. Proton-CachyOS 11은 `/dev/ntsync`가 열리면 ntsync를 씁니다. 게임의 시작 옵션에 `PROTON_NO_NTSYNC=1 %command%`를 넣으면 그 게임만 fsync로 바뀝니다.

같은 VM과 방법, 10라운드, `-O3` 빌드, 테스트 전체에 걸린 밀리초:

| 테스트 | ntsync | fsync |
|---|---|---|
| 스레드 4개가 뮤텍스 하나를 모두 합쳐 10만 번 잡기 | 1230 | 23 |
| 스레드 둘이 이벤트로 서로 깨우기, 10만 번 왕복 | 2148 | 101 |
| 켜진 이벤트 대기, 리셋 후 다시 켜기, 다른 이벤트 폴링: 20만 번 | 410 | 121 |
| 켜진 이벤트 4개에 WaitForMultipleObjects, 10만 번 | 150 | 21 |
| 경합 없는 뮤텍스, 잠금·해제 20만 쌍 | 192 | 95 |

D3D11, D3D12, .NET, 힙, 파일, 프로세스 시작은 차이가 없습니다.

기본값을 바꾸지 않은 이유:

- fsync는 경합 없는 동작을 사용자 공간에서 처리하고, 잠들기 전에 스핀을 돕니다. 이 반복문은 바로 그 부분을 잽니다. VM에서는 스레드를 깨우는 비용이 실제 PC보다 훨씬 커서, 위의 두 행은 과장된 값입니다.
- 게임이 한 프레임에서 이 호출에 쓰는 시간은 작고, VM에는 GPU가 없어 프레임 속도를 잴 수 없습니다.
- ntsync는 Windows 동작을 그대로 구현합니다. fsync는 일부를 근사하며, fsync에서 멈추는 게임이 알려져 있습니다. Valve의 Proton 11이 ntsync로 옮긴 이유입니다.

바쁜 스레드 하나와 많은 잠금 때문에 느린 게임이라면 `PROTON_NO_NTSYNC=1`을 써 볼 만합니다.

## 3. Ryzen X3D와 CPU 전원

- CCD가 두 개인 X3D(7900X3D, 7950X3D, 9900X3D, 9950X3D)는 `amd_x3d_vcache` 드라이버가 `/sys/bus/platform/drivers/amd_x3d_vcache/*/amd_x3d_mode`를 제공합니다. udev 규칙이 부팅 때 `cache`로 설정해 amd-pstate의 선호 코어 순위에서 V-Cache 코어가 앞에 오게 합니다. BIOS의 CPPC Dynamic Preferred Cores가 "Driver"여야 파일이 생깁니다. CCD가 하나인 X3D(7800X3D, 9800X3D)는 필요 없습니다.
- 게이밍 모드는 이 값을 다시 `cache`로 맞추고, 끌 때 켜기 전 값으로 되돌립니다.
- **게임 전용 CCD (2026-12-01):** CCD가 둘인 X3D에서 게이밍 모드가 켜져 있는 동안(버튼 또는 GameMode 게임) V-Cache CCD는
  게임만 씁니다. V-Cache CCD는 "CCD0"로 가정하지 않고 sysfs 캐시 토폴로지(`cpu*/cache/index3`의 `size`와
  `shared_cpu_list`)에서 L3가 가장 큰 영역으로 찾습니다. L3 영역이 하나이거나 크기가 모두 같은 CPU(7800X3D, 9950X, Intel)는
  아무것도 하지 않습니다. 하는 일(`delay-gamemode-root`, 모두 `/run/delay-gamemode/ccd`에 이전 값과 함께 기록, 끌 때와
  게임/GameMode가 죽었을 때 정확히 되돌림):
  - `system.slice`, 사용자의 `background.slice`, 게임이 아닌 앱 단위(`app.slice`의 scope/service: 브라우저, 메신저 등)에
    `AllowedCPUs=<다른 CCD>`(cgroup cpuset, systemd 사용자 관리자에 이미 위임되어 있음).
  - 게임의 단위(GameMode에 등록된 게임 pid가 들어 있는 단위, 또는 Steam·Lutris·Heroic·gamescope·wineserver·Sober가 든
    단위)에 `AllowedCPUs=<V-Cache CCD>`. GameMode의 `pin_cores`가 고르는 코어와 같은 집합입니다(같은 sysfs 값).
  - GPU와 네트워크 카드 인터럽트(`msi_irqs`)를 다른 CCD로(게임 중에는 irqbalance가 멈춰 있음). 커널이 관리하는 인터럽트
    (NVMe 큐 등)는 쓰기를 거부하므로 그대로입니다.
  - `session.slice`(KWin, plasmashell, PipeWire)는 건드리지 않습니다: 게임 화면과 소리가 지나가는 길이라 배경 작업과 같은
    CCD에 몰아넣지 않습니다.
- Intel(라운드 18): `intel_pstate`에는 cpufreq `boost` 파일이 없어서, 게이밍 모드가 `intel_pstate/no_turbo=0`(터보 부스트 켬)과
  `hwp_dynamic_boost=1`(I/O를 기다린 뒤, 예를 들어 GPU 펜스에 깨어난 게임 스레드의 CPU 최소 성능을 HWP가 유휴에서 천천히 올리는
  대신 바로 올림)도 설정합니다. 게임이 끝나면 둘 다 되돌립니다. 하이브리드 CPU(P코어와 E코어, E코어 4개 이상)에서는 위의
  게임 전용 분리가 같은 방식으로 동작합니다: 게임은 P코어, 시스템·배경 앱과 GPU/NIC 인터럽트는 E코어.
- Zen 5 커널(라운드 18): `linux-delayos-znver5`(`delay-cpu-opt`, Ryzen 9000의 znver5 레벨)도 다른 레벨처럼 NVIDIA 모듈, DKMS용
  헤더, 드라이버 앱 커널 목록에 들어갑니다. 전에는 `-v3`, `-v4`, `-znver4`만 찾았습니다.
  - 버튼을 켠 뒤 새로 시작한 앱은 다음 게임 시작(GameMode 훅) 때 다시 나눕니다.
- `scx_lavd --help` 확인 결과: `--cpu-pref-order`는 코어 압축(balanced/powersave)에서만 쓰이고 `--performance`는 모든 코어를 활성으로 둡니다. 그래서 V-Cache 코어 고정은 스케줄러 옵션이 아니라 ① 커널 선호 코어 순위(`amd_x3d_mode=cache`)와 ② GameMode의 `pin_cores=yes`(캐시가 큰 코어/P-코어에 게임 고정, `/etc/gamemode.ini`)로 합니다. ②는 `delay-game %command%`나 `gamemoderun`으로 실행한 게임에 적용됩니다.
- AMD: 커널 기본이 `amd_pstate=active`(EPP)입니다. 평소에는 power-profiles-daemon의 균형 프로필(powersave 거버너 + balance_performance), 게이밍 모드에서는 performance 프로필 + performance 거버너 + EPP performance.
- Intel: 같은 EPP 경로(`intel_pstate`). P/E 코어 구분은 LAVD가 코어 용량으로 처리하고 GameMode `pin_cores`가 게임을 P-코어에 둡니다.

## 4. GPU 드라이버 (`delay-gpu-setup`)

ISO에는 모든 제조사 드라이버가 들어 있고, 설치된 시스템은 실제 GPU에 맞게 정리합니다.

| GPU | 결과 |
|---|---|
| AMD | `mesa`, `vulkan-radeon`, 32비트 |
| Intel | `mesa`, `vulkan-intel`, 32비트, `intel-media-driver` |
| NVIDIA Turing 이상(GTX 16xx, RTX) | `linux-delayos-nvidia-open`(커널과 함께 빌드), `nvidia-utils`, `lib32-nvidia-utils`, `libva-nvidia-driver`, 절전 서비스 |
| NVIDIA Maxwell/Pascal/Volta | `nvidia-580xx-dkms`와 utils(CachyOS 저장소에 있을 때). 설치할 수 없으면 NVIDIA 패키지를 지워 nouveau로 동작 |
| NVIDIA Kepler 이하 | nouveau(470xx/390xx 드라이버는 Wayland를 지원하지 않음) |
| NVIDIA 없음 | NVIDIA 패키지 제거 |

- CachyOS(`linux-cachyos-nvidia-open`)처럼 NVIDIA 모듈은 커널과 함께 미리 빌드됩니다(18차): DelayOS 커널마다(`linux-delayos`와 CPU 수준별 빌드)
  DelayOS 모듈 키로 서명한 `<커널>-nvidia-open` 패키지가 있습니다. DKMS·커널 헤더·컴파일러가 필요 없어 ISO에 넣지 않고, 커널 업데이트가 모듈 빌드를 기다리지도 않습니다.
  드라이버도 ISO에 없습니다: NVIDIA GPU가 있는 PC에 DelayOS를 설치할 때 `delay-gpu-setup`이 `[delayos]`에서 설치하고, 인터넷이 없으면
  처음 인터넷에 연결된 부팅 때까지 nouveau로 화면을 띄웁니다(`delay-online-setup`). `[delayos]`에는 모듈과 정확히 같은 버전의 `nvidia-utils`,
  `lib32-nvidia-utils`, `opencl-nvidia`, `nvidia-settings`가 있어서(`tools/repo-build.sh`가 커널을 빌드할 때 고정) Arch 업데이트가 모듈보다 앞서 나가지 않습니다.
  예비 커널 `linux-lts`는 nouveau를 씁니다. xpadneo와 v4l2loopback도 같은 방식입니다(`linux-delayos-xpadneo`, `linux-delayos-v4l2loopback`).
- 아직 DKMS가 필요한 드라이버(580xx 레거시, broadcom-wl, AUR)는 설치할 때 커널 헤더와 `base-devel`을 인터넷에서 함께 받습니다.
  Secure Boot를 켜도 DKMS 모듈은 로드됩니다(`linux-delayos`는 모듈 서명을 강제하지 않음, 커널에 "서명 없는 모듈" 표시만 남음). 안티치트 모드 커널은 자기 서명 모듈을 씁니다.
- NVIDIA Turing 노트북 GPU(GTX 16xx·RTX 20xx 모바일)는 `delay-gpu-setup`이 쓰지 않을 때 전원을 끄는 설정(`NVreg_DynamicPowerManagement=0x02`와 udev 규칙)을 넣습니다. Ampere 이후는 드라이버가 기본으로 합니다.
- CPU 맞춤 패키지를 켜면 Mesa와 NVIDIA 패키지도 CachyOS 저장소 것으로 바뀝니다(저장소 순서가 Arch보다 위).
- NVIDIA 설정 (2026-12-01 재검토, GPU 세대별로 NVIDIA 권장값):

  | 세대 | 드라이버 | GSP 펌웨어 | `nvidia_drm` | 셰이더 캐시 |
  |---|---|---|---|---|
  | Turing 이상(GTX 16xx, RTX 20xx~50xx) | 오픈 모듈 `linux-delayos-nvidia-open` (NVIDIA 권장, Blackwell은 이것만 지원) | 항상 켜짐: 오픈 모듈은 GSP 위에서만 동작하고 `NVreg_EnableGpuFirmware=0`은 닫힌 모듈 전용 | `modeset=1 fbdev=1` | 10 GiB, 넘으면 정리 |
  | Maxwell/Pascal/Volta | `nvidia-580xx-dkms` | 해당 없음(GSP가 없는 GPU) | `modeset=1 fbdev=1` | 같음 |
  | Kepler 이하 | nouveau | - | - | Mesa 10 GB |

  "GSP를 끄면 끊김이 줄어든다"는 조언은 Turing/Ampere에서 닫힌 모듈을 쓸 때의 이야기입니다. DelayOS는 그 GPU에 닫힌 모듈을
  설치하지 않으므로 고를 것이 없고, 그래서 `NVreg_EnableGpuFirmware`를 넣지 않았습니다(`/etc/modprobe.d/delay.conf`의 주석).
  `fbdev=1`은 570 드라이버부터 NVIDIA 기본값이며(화면 전환 깜빡임 없는 콘솔, 절전 뒤 VT), 580xx도 지원합니다.
  셰이더 캐시: `__GL_SHADER_DISK_CACHE_SIZE=10737418240`은 그대로, `__GL_SHADER_DISK_CACHE_SKIP_CLEANUP=1`은 뺐습니다. 이 값은
  크기 검사 자체를 끄므로 캐시가 한없이 자랐습니다. 그 밖의 `__GL_*` 조정은 게임마다 결과가 달라 넣지 않았습니다.

### 라운드 17: GPU 기본값 점검 (2026-12-04)

| 항목 | 결과 |
|---|---|
| `MESA_SHADER_CACHE_MAX_SIZE=10G`, `__GL_SHADER_DISK_CACHE_SIZE` 10 GiB | 이미 있음 (`etc/environment.d/90-delayos.conf`) |
| `__GL_THREADED_OPTIMIZATIONS` | 전체에는 넣지 않음: 일부 OpenGL 게임을 깨뜨리거나 느리게 하고 Vulkan/DXVK에는 효과가 없음. 게임별로만: `__GL_THREADED_OPTIMIZATIONS=1 delay-game %command%` (DelayStrap은 Roblox용 옵션으로 제공) |
| Proton의 DXVK / VKD3D-Proton | 기본값: 드라이버가 지원하면 graphics pipeline library(GPL)로 컴파일 끊김이 줄어, 비공식 "async" 포크가 필요 없음(안티치트 위험으로 넣지 않음). 설정할 것 없음 |
| `RADV_PERFTEST` | 넣지 않음: 실험 옵션이고 여기서 효과를 잴 수 없음(`gpl`은 없어졌고 GPL이 RADV 기본) |
| AMD `pp_power_profile_mode` = `3D_FULL_SCREEN` | 게이밍 모드에 새로 추가(5장). 실기 확인 필요 |
| gamescope | 선택만: `DELAY_GAMESCOPE=1 delay-game %command%` 또는 `delay-gamemode gamescope on` (5장) |

## 5. 게이밍 모드

제어 센터 스위치(Win+G) 또는 `delay-gamemode on|off`. GameMode를 쓰는 게임이 시작되면 하드웨어 부분과 백그라운드 작업 정지는 스위치 없이도 적용됩니다(`gamemode.ini`의 훅; 백그라운드 작업 정지는 예전에는 버튼에서만). 훅은 작업을 백그라운드로 넘기고 바로 끝나므로 게임 시작을 기다리게 하지 않습니다.

| 켤 때 | 끌 때 |
|---|---|
| 전원 프로필 performance | 켜기 전 프로필 |
| 모든 코어 거버너 performance, EPP performance | 코어별로 켜기 전 값 |
| (Round 17: CPU 스케줄러는 커널 BORE 그대로; 이전 버전이 바꾸던 `scx_lavd --performance`는 끌 때 되돌림) | 켜기 전 스케줄러와 모드 |
| X3D `amd_x3d_mode=cache` | 켜기 전 값 |
| AMD GPU `power_dpm_force_performance_level=high` (잠든 외장 GPU는 깨우지 않음) | 켜기 전 값(보통 auto) |
| AMD GPU 작업 부하 `pp_power_profile_mode` = `3D_FULL_SCREEN` (라운드 17; CUSTOM 프로필은 그대로) | 켜기 전 프로필 번호 |
| packagekit, fwupd, irqbalance와 유지 보수 타이머 정지: snapper, 일일 스냅샷, fstrim, updatedb/plocate, man-db, pkgfile, logrotate, shadow, paccache, 키링 갱신 ([system-optimization.md](system-optimization.md)) | 실행 중이던 타이머만 다시 시작(버튼과 게임 중 마지막 하나가 끝날 때) |
| KWin 블러 등 효과 해제, Baloo 일시 정지, Discover 알림 정지 | 로드되어 있던 효과만 다시 로드, 재개 |
| CCD가 둘인 X3D: 게임은 V-Cache CCD, 시스템·배경·다른 앱과 GPU/NIC 인터럽트는 다른 CCD (3장) | 단위별 이전 `AllowedCPUs`와 인터럽트별 이전 친화성 |
| (라운드 18, 모든 CPU) 게임이 든 앱 유닛의 `CPUWeight=400` (다른 유닛은 100): CPU를 서로 원할 때 브라우저나 컴파일이 가져가던 몫이 4분의 1로 줄어듦. 남는 코어가 있으면 달라지는 것 없음 | 켜기 전 유닛의 가중치 (`/run/delay-gamemode/weight`) |
| (라운드 18) Store 인기 패키지 미리 받기와 안티치트 정보 갱신도 멈춤 | 타이머 다시 시작 |
| (라운드 18) 게임 중 알림 배너를 띄우지 않음(`delay-notify-inhibit`: 알림 서버 자체의 억제 기능. 배터리 부족 같은 중요 알림은 그대로 표시되고, 나머지는 알림 목록에 쌓임). `~/.config/delayosrc`의 `[Gaming]`에 `MuteNotifications=false`를 넣으면 끔 | 마지막 게임이 끝나면 저절로 해제 (GameMode 클라이언트 수를 5초마다 확인) |
| Steam 셰이더 사전 처리(`fossilize_replay`) 일시 정지(SIGSTOP): 켤 때 이미 돌던 것, 게임이 시작될 때는 전부 | 같은 프로세스(pid + 시작 시각 확인)만 SIGCONT |

`fossilize_replay`는 평소에도 가장 낮은 우선순위(ananicy `BG_CPUIO`: nice 16, SCHED_IDLE, 유휴 I/O, VM에서 확인)로 돕니다.
버튼을 켠 뒤 Steam이 새로 시작한 것(게임을 실행하기 직전의 "Vulkan 셰이더 처리")은 멈추지 않습니다. 그것을 멈추면 게임
실행이 사람이 "건너뛰기"를 누를 때까지 멈추기 때문입니다. 게임이 실제로 시작되면(GameMode 훅) 그때 도는 것을 모두 멈춥니다.

알림: 켜고 끌 때의 알림은 하나만 보이고 다음 전환이 그것을 바꿉니다(`notify-send -r`, 15번 빠르게 눌러도 알림 하나).

바꾸기 전 값은 `/run/delay-gamemode/saved`에 기록합니다(`sudo delay-gamemode-root status`로 확인). 버튼과 게임 훅이 겹치면 마지막 하나가 끝날 때 되돌립니다. 재부팅하면 모두 기본값입니다. 실제로 바꾼 값만 기록하고 되돌립니다. GameMode는 거버너(performance)를 훅보다 먼저 바꾸고 훅보다 먼저 되돌리므로, 이미 목표값인 항목은 건드리지 않습니다(예전에는 그 값을 "원래 값"으로 저장해 게임이 끝난 뒤에도 CPU가 performance로 남았습니다). AMD GPU 전원 단계는 GameMode가 아니라 이 훅이 맡습니다(`gamemode.ini`의 GPU 설정은 꺼 둠: 게임 시작마다 pkexec 두 번).

깊은 CPU 절전 상태(C-state) 차단은 넣지 않았습니다. 발열과 부스트 클럭에 손해가 될 수 있고 효과가 게임마다 다릅니다.

### 게임별 옵션 (`delay-game`)

강제하지 않습니다. 원하는 게임의 Steam 시작 옵션에 `delay-game %command%`를 넣습니다.

- 항상: GameMode(`gamemoderun`: 성능 전원 프로필·거버너·LAVD 게이밍 모드(훅), 화면 꺼짐 방지, X3D/P-코어 고정). `DELAY_GAMEMODE=0`이면 대신 `delay-game-power`(성능 전원 프로필 유지 + 화면 꺼짐 방지)
- `delay-gamemode mangohud on|off|toggle`: 다음에 실행하는 게임부터 MangoHud 표시
- `delay-gamemode gamescope on|off|toggle`: gamescope 안에서 실행(모니터 기본 해상도, 전체 화면). 추가 인수는 `~/.config/delayos/gaming.conf`의 `gamescope_args=-w 1920 -h 1080 -F fsr` 또는 `DELAY_GAMESCOPE_ARGS`
- AMD Anti-Lag: Mesa 26.3의 RADV가 `VK_AMD_anti_lag`를 스스로 제공하고(DelayOS의 Mesa 26.3.1 `libvulkan_radeon.so`에서
  확인, 켜는 환경 변수나 driconf 옵션 없음), VKD3D-Proton 3.0 이상(Proton의 D3D12 게임)은 드라이버가 제공하면 알아서
  씁니다. 그래서 켤 것이 없습니다. 외부 레이어(low_latency_layer 등)는 넣지 않았습니다. 프레임 간격이 나빠지는 게임은
  `gaming.conf`의 `amd_anti_lag=0`(모든 게임) 또는 `DELAY_AMD_ANTI_LAG=0 delay-game %command%`(그 게임만)으로 끕니다:
  `VKD3D_DISABLE_EXTENSIONS=VK_AMD_anti_lag`(VKD3D-Proton의 공식 스위치). VKD3D-Proton은 프레임 생성과 함께 쓸 때를 아직
  고려하지 않는다고 적고 있습니다. DXVK(D3D9~11)는 이 확장을 쓰지 않습니다. 이 VM에는 AMD GPU가 없어 지연 감소 자체는
  재지 못했습니다.
- GPU 제조사의 최신 업스케일러(라운드 18. 2026-12-11부터 윈도우처럼 기본으로 꺼짐(게임에 들어 있는 업스케일러 사용). `gaming.conf`의 `upscaler_latest=1` 또는 `DELAY_UPSCALER_LATEST=1`로 켬):
  - NVIDIA RTX: Proton의 NGX 업데이터(`PROTON_ENABLE_NGX_UPDATER=1`)가 NVIDIA의 최신 DLSS 파일을 받고, dxvk-nvapi의 드라이버 설정
    덮어쓰기가 Super Resolution과 Ray Reconstruction에 최신 프리셋(RTX 40/50에서는 DLSS 4 트랜스포머 모델)을 고르고 게임의 프레임
    생성을 올립니다(RTX 50은 멀티 프레임 생성). Windows에서 NVIDIA 앱의 "DLSS 오버라이드"가 하는 일입니다. DLSS만 끄려면
    `dlss_latest=0` / `DELAY_DLSS_LATEST=0`.
  - AMD RX 9000(RDNA 4: `ip_discovery`의 그래픽 IP 12, 없으면 Navi 48/44 PCI ID): `PROTON_FSR4_UPGRADE=1`. Proton-CachyOS 소스로 만든
    Proton(proton-delayos, GE)이 FSR 3.1을 넣은 게임에서 FSR 4를 씁니다. 다른 Proton은 무시합니다. RDNA 3 이하는 켜지 않습니다
    (거기서는 FSR 4가 에뮬레이션으로 돌아 얻는 것보다 드는 것이 큼).
  - Intel GPU: `PROTON_XESS_UPGRADE=1`(최신 XeSS 라이브러리, 같은 Proton).
- NVIDIA Smooth Motion(드라이버 590 이상, RTX 40/50): DLSS 프레임 생성이 없는 게임에도 드라이버가 프레임을 만들어 넣습니다. 입력 지연이
  늘어서 기본은 꺼짐: `gaming.conf`의 `smooth_motion=1` 또는 `DELAY_SMOOTH_MOTION=1 delay-game %command%`
  (`NVPRESENT_ENABLE_SMOOTH_MOTION=1`).
- Resizable BAR는 펌웨어(BIOS) 설정입니다("Re-Size BAR Support" + "Above 4G Decoding"). `sudo delay-diag`가 GPU마다 창 크기를
  보여 줍니다(`resizable bar ...: 16384 MB window, on`. 256 MB면 꺼짐). 드라이버가 BAR를 직접 키우는 `NVreg_EnableResizableBar=1`은
  넣지 않았습니다: 여기서 시험할 수 없고 BIOS 설정이 지원되는 방법입니다.
- 게임별로 끄기: `DELAY_MANGOHUD=0 DELAY_GAMESCOPE=0 DELAY_GAMEMODE=0 DELAY_AMD_ANTI_LAG=0 DELAY_UPSCALER_LATEST=0 delay-game %command%`
- 게임 우선순위: GameMode가 기본 nice(0)인 게임만 nice -5로(`gamemode.ini` `renice=5`, 전에는 -10), I/O는 best-effort
  최고 단계(`ioprio=0`). Steam으로 시작한 게임은 Steam의 `reaper`(ananicy: -4)에서, ananicy가 아는 게임 1만여 개는
  "Game"(-5)에서 이미 그 값을 받습니다(GameMode는 기본값이 아닌 게임은 건드리지 않음). 실시간 스레드는 rtkit으로만
  (PipeWire가 받음). 사용자 프로그램에 `rtprio` 한도는 없습니다. Wine 11.23의 wineserver는 rtkit을 쓰지 않고, Windows
  스레드 우선순위(오디오의 TIME_CRITICAL 포함)를 nice 한도(-15까지) 안의 값으로 옮깁니다. 측정은 system-optimization.md 13장.

## 위험과 한계

- **외부 저장소 신뢰:** CPU 맞춤 패키지를 켜면 시스템 패키지 대부분을 CachyOS가 빌드하고 서명한 것으로 받습니다. CachyOS 저장소가 멈추거나 키가 바뀌면 업데이트가 막힙니다. 이때 `delay-cpu-opt disable`로 Arch로 돌아갑니다.
- **업데이트로 인한 고장:** CachyOS 저장소는 Arch보다 며칠 앞서거나 늦을 수 있습니다. DelayOS가 직접 빌드한 패키지(`kwin-effect-rounded-corners-git` 등)는 KWin이 올라가면 다시 빌드해야 합니다. 이는 `pacman -Syu` 전반의 문제이며 최적화 저장소에서도 같습니다.
- **CPU를 바꿀 때:** v4/znver4 패키지를 쓰던 디스크를 AVX-512가 없는 PC에 옮기면 부팅되지 않습니다. 옮기기 전에 `delay-cpu-opt disable`을 실행하세요.
- **가상 머신:** 호스트 CPU가 그대로 보이면 그 수준으로 설치됩니다. VM을 다른 호스트로 옮길 때도 위와 같습니다.
