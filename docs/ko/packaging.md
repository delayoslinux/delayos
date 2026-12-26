# DelayOS 패키지 저장소

DelayOS는 자체 pacman 저장소를 운영합니다. 커널, DelayOS 고유 구성(셸, 앱, 설정, 브랜딩), Proton, 그리고 CPU 수준별로 다시 빌드한 핵심 패키지를 여기서 배포합니다. 설치된 PC는 `pacman -Syu`만으로 DelayOS 자체의 업데이트를 받습니다.

빌드 장비는 VM 한 대(8 vCPU, RAM 10GB)입니다. 빌드 팜이 아니므로 Arch 전체(1000개 이상)를 다시 빌드하지 않습니다. 직접 빌드하는 것은 아래 "무엇을 빌드하나"에 적은 목록이 전부이고, 나머지는 Arch 저장소의 패키지를 그대로 씁니다.

## 저장소 구성

| 저장소 | GitHub 릴리스 태그 | 패키지 아키텍처 | 컴파일 대상 | 내용 |
|---|---|---|---|---|
| `[delayos]` | `repo-delayos` | `x86_64`, `any` | `-march=x86-64` | `linux-delayos`, `pahole`, `delayos-*`, `proton-delayos`, `delayos-sb-general` |
| `[delayos-v3]` | `repo-delayos-v3` | `x86_64_v3` | `-march=x86-64-v3` | 선별 재빌드, `linux-delayos-v3` |
| `[delayos-v4]` | `repo-delayos-v4` | `x86_64_v4` | `-march=x86-64-v4` | 선별 재빌드, `linux-delayos-v4` |
| `[delayos-znver4]` | `repo-delayos-znver4` | `x86_64_v4` | `-march=znver4` | 선별 재빌드, `linux-delayos-znver4` |

`/etc/pacman.conf`에서의 순서는 수준 저장소, `[delayos]`, `[core]`, `[extra]`, `[multilib]`입니다. pacman은 패키지를 처음 찾은 저장소에서 가져오므로 위에 있는 저장소가 이깁니다.

```ini
# >>> DelayOS CPU-optimized repositories (managed by delay-cpu-opt, do not edit) >>>
[delayos-v3]
Include = /etc/pacman.d/delayos-mirrorlist
# <<< DelayOS CPU-optimized repositories <<<

# >>> DelayOS repository (managed by delay-cpu-opt, do not edit) >>>
[delayos]
Include = /etc/pacman.d/delayos-mirrorlist
# <<< DelayOS repository <<<
```

`/etc/pacman.d/delayos-mirrorlist`(패키지 `delayos-mirrorlist`)는 한 줄입니다.

```
Server = https://github.com/delayoslinux/delayos/releases/download/repo-$repo
```

### 호스팅: GitHub Releases

저장소 하나가 릴리스 하나입니다. 릴리스의 첨부 파일이 `*.pkg.tar.zst`, `*.pkg.tar.zst.sig`, `<저장소>.db`, `<저장소>.db.sig`, `<저장소>.files`, `<저장소>.files.sig`입니다. pacman은 `Server` 주소 뒤에 파일 이름을 붙여 내려받고, GitHub이 저장 서버로 넘기는 리디렉션을 따라갑니다.

GitHub Pages를 쓰지 않은 이유는 크기 제한입니다. Pages는 사이트 전체 1GB, 파일당 100MB이고 커널 패키지 하나가 이미 100MB를 넘습니다. Releases의 제한은 다음과 같고 `tools/repo-publish.sh`가 올리기 전에 확인합니다.

- 첨부 파일 하나에 2GiB. 지금 가장 큰 패키지는 `proton-delayos`(약 400MB)입니다.
- 릴리스 하나에 첨부 1000개. 패키지마다 파일이 2개이므로 저장소당 약 490개까지입니다.
- 파일 이름에는 `A-Za-z0-9._-`만 남습니다. 다른 문자는 GitHub이 `.`으로 바꿉니다(`pahole-1:1.32-2` → `pahole-1.1.32-2`). 그래서 풀에 넣을 때 파일 이름을 먼저 같은 규칙으로 바꾸고 DB에는 그 이름을 기록합니다. 올린 뒤 GitHub이 저장한 이름이 다르면 게시를 멈춥니다.

릴리스는 `make_latest: false`로 만들어서 ISO 릴리스가 "Latest"로 남습니다.

### 서명

저장소 키는 Secure Boot 키 두 벌과 별개인 세 번째 키입니다.

- `tools/make-delayos-repo-key.sh [OUTDIR]`가 만듭니다. 인증 전용 주 키(ed25519, 만료 없음)와 서명 보조 키(3년)입니다. 사용자 PC가 신뢰하는 것은 주 키의 지문이므로 보조 키는 신뢰를 건드리지 않고 교체할 수 있습니다.
- 비공개 키는 저장소 밖(`OUTDIR`)에만 있습니다. `delayos-repo-master.asc`는 오프라인으로 옮기고, 빌드 VM에는 `delayos-repo-signing.asc`(보조 키만)를 둡니다.
- 공개 키만 저장소에 들어갑니다: `packages/delayos-keyring/delayos.gpg`, `delayos-trusted`, `delayos-revoked`. `delayos-keyring` 패키지가 이 파일을 `/usr/share/pacman/keyrings/`에 설치하고 `pacman-key --populate delayos`를 실행합니다.
- `tools/repo-publish.sh`는 실행할 때 환경 변수로 키 파일 경로(`DELAYOS_REPO_KEY`)와 토큰(`GITHUB_TOKEN`)을 받습니다. 키는 tmpfs의 임시 GnuPG 홈에 넣었다가 끝나면 지웁니다. 가져온 키의 지문이 `delayos-trusted`와 다르면 서명하지 않습니다.
- 패키지마다 분리 서명(`.sig`)을 만들고 DB와 files DB도 서명합니다. 클라이언트는 pacman 기본값 `SigLevel = Required DatabaseOptional`로 검증합니다.

## 무엇을 빌드하나

### 1. DelayOS 자체 (`[delayos]`, 아키텍처 `any`)

이전에는 DelayOS 고유 파일이 모두 ISO의 `airootfs`에 구워져 있어서 설치 뒤에는 바뀌지 않았습니다. 이제는 패키지입니다.

| 패키지 | 내용 |
|---|---|
| `delayos-settings-base` | sysctl, udev, zram, systemd 한도, modprobe, `delay-cpu-opt`, `delay-gamemode`, `delay-gpu-setup`, `delay-steam-compat`, `delay-eac` |
| `delayos-branding` | 로고, `os-release`, Plymouth, SDDM 테마, 배경 화면, `delayfetch` |
| `delayos-shell` | 플라스모이드, `DelayShell`/`DelayUI` QML, 룩앤필, 창 장식, 색 구성, `DelayOS` 아이콘 테마, KDE 기본 설정(`/etc/xdg`, `/etc/skel/.config`) |
| `delayos-apps` | PySide6 앱(설정, 스토어, 작업 관리자, 파일 탐색기, 메모장, 계산기 등)과 `delay-sys-helper` |
| `delayos-delaystrap` | DelayStrap(Roblox 실행기). 이미지에 없고 `delayos-desktop`의 의존성도 아닙니다. 딜레이스토어가 설치·제거합니다 |
| `delayos-winsetup` | Secure Boot 체인(`delay-winsetup`, 커널 훅), 예전에 만든 숨겨진 Windows 유지; `delayos-winboot`를 대체하고 없어진 "Windows 전환"(17라운드)의 흔적을 정리 |
| `delayos-keyring` | 저장소 공개 키 |
| `delayos-mirrorlist` | `/etc/pacman.d/delayos-mirrorlist` |
| `delayos-desktop` | 위 전부에 의존하는 메타 패키지 |

**파일은 옮기지 않았습니다.** 모든 작업 스트림이 지금처럼 `profile/airootfs/<최종 경로>`에서 편집합니다. 패키지마다 `packages/delayos-<이름>/files.list`가 자기 파일을 적어 두고, PKGBUILD가 그 목록대로 트리에서 복사합니다(`tools/content-pkgs.sh`). 같은 파일이 두 군데 있지 않습니다.

- 목록 형식: airootfs 기준 경로 한 줄에 하나. `/`로 끝나면 그 아래 전부, 글로브 가능, `!`로 시작하면 제외.
- `packages/delayos-live-only.list`: 라이브 ISO와 설치 프로그램만 쓰는 파일(Calamares 설정, 라이브 자동 로그인, `delay-postinstall` 등). 패키지에 넣지 않습니다.
- `tools/content-pkgs.sh check`: 모든 파일이 정확히 한 패키지 또는 live-only에 속하는지 검사합니다. **`airootfs`에 파일을 추가하면 해당 `files.list`에 들어가는지 이 명령으로 확인하세요.** 어디에도 없으면 빌드가 멈춥니다(업데이트되지 않는 파일이 생기는 것을 막기 위해서입니다).
- 실행 권한은 지금처럼 `profile/profiledef.sh`의 `file_permissions`에서 읽습니다. `/usr/bin`, `/usr/local/bin`은 항상 755입니다.
- 사용자가 고칠 수 있는 `/etc` 파일은 `backup=()`에 자동으로 들어갑니다(고친 파일은 유지되고 새 파일은 `.pacnew`). pacman 훅, systemd 유닛, sudoers, 자동 시작 항목, `/etc/skel`은 제외합니다.
- 버전은 빌드 시각(`2026.11.26.0909`)입니다. 내용 해시가 그대로인 패키지는 다시 빌드하지 않으므로 사용자는 바뀐 패키지만 받습니다.
- Python 바이트코드는 패키지에 들어 있습니다(checked-hash).

**ISO 빌드:** `build.sh`가 `tools/repo-build.sh --no-chroot content`로 같은 패키지를 **게시용 풀(`$DELAYOS_REPO_STATE`, 기본 `/var/lib/delayos-repo`)에서** 만들어 로컬 저장소에 넣고(내용이 그대로인 패키지는 저장소에 이미 있는 버전을 그대로 씁니다. 빌드마다 따로 풀을 쓰던 때는 ISO에만 새 버전이 들어가 설치한 PC의 `pacman -Syu`가 "local is newer"라고 경고했습니다. 바뀐 패키지는 `repo-publish.sh`를 돌릴 때까지 저장소보다 새것이므로 ISO를 만든 뒤에는 바로 게시합니다), 조립한 프로필의 `airootfs`에서 패키지가 가진 파일과 그 `file_permissions` 항목을 뺍니다(`content-pkgs.sh strip`). `packages.x86_64`에 패키지 이름이 있으므로 pacstrap이 설치합니다. 저장소 키가 없으면 `delayos-keyring`과 `delayos-desktop`을 빼고 경고합니다. 이 경우 설치된 시스템은 `[delayos]`를 쓰지 않습니다.

**설치된 시스템:** Calamares가 라이브 이미지를 복사하므로 pacman DB도 함께 넘어가고 파일은 패키지 소유가 됩니다. `delay-postinstall`이 `delay-cpu-opt repo-setup`을 불러 `[delayos]` 블록을 `[core]` 위에 넣습니다(키링과 미러 목록이 있을 때만).

**이전 ISO로 설치한 PC:** 파일이 패키지 소유가 아니어서 처음 한 번은 덮어쓰기를 허용해야 합니다.

```bash
sudo pacman -U delayos-keyring-*.pkg.tar.zst delayos-mirrorlist-*.pkg.tar.zst   # 릴리스 repo-delayos에서 받은 파일
sudo delay-cpu-opt repo-setup
sudo pacman -Sy --overwrite '*' delayos-desktop
```

### 2. 커널

`kernel/linux-delayos/PKGBUILD` 하나에서 네 가지를 만듭니다. 바뀌는 값은 `_pkgsuffix`와 `_processor_opt` 둘뿐입니다.

| 패키지 | 저장소 | `_processor_opt` |
|---|---|---|
| `linux-delayos` | `[delayos]` | `generic_v1` |
| `linux-delayos-v3` | `[delayos-v3]` | `generic_v3` |
| `linux-delayos-v4` | `[delayos-v4]` | `generic_v4` |
| `linux-delayos-znver4` | `[delayos-znver4]` | `zen4` |

이름이 다르므로 `linux-delayos`(모든 x86-64용)는 항상 설치된 채로 GRUB의 대체 항목으로 남습니다. 수준별 커널은 `delay-cpu-opt kernel install`로 고릅니다. 커널을 CPU 수준에 맞춰 얻는 프레임 차이는 보통 1% 안팎이므로 v4와 znver4 커널은 빌드 시간이 남을 때만 만들어도 됩니다.

**소스와 패치 (7.3.6-3부터):** DelayOS 커널은 kernel.org의 공식 안정판(`linux-7.3.7.tar.xz`)을 받아 kernel.org PGP 서명(`.tar.sign`, Linus Torvalds·Greg Kroah-Hartman 키, `kernel/pgp-keys/`)으로 확인한 뒤 아래 패치만 얹습니다. 빌드 옵션과 PKGBUILD 구조는 DelayOS 자체 것입니다. 패치는 모두 원 저작자의 머리말(저작자·서명)을 그대로 둡니다. 7.3.7-1(라운드 15)에서 `0007`(Rust `-Cprofile-sample-use`)은 본선에 들어가 빠졌고, `0003`(BBRv3)은 `tcp_disconnect()`의 문맥 한 줄만 7.3.7에 맞췄습니다(docs/reports/round15-kernel.md).

| 패치 | 출처(고정) | 하는 일 |
|---|---|---|
| `0001-more-ISA-levels-and-uarches-for-kernel-7.3.patch` | graysky2/kernel_compiler_patch `a814e64f` (6.16+ 패치를 7.3에 맞춰 옮김. 32비트에만 쓰이는 옵션 5개는 7.3 그대로 두어 Kconfig 순환 의존을 피함) | x86-64-v2/v3 수준, Zen 4 등 CPU 계열 선택 (`X86_64_VERSION`, `MZEN4`) |
| `0002-x86-Kconfig.cpu-allow-x86-64-v4.patch` | DelayOS | `X86_64_VERSION=4` 허용 (`linux-delayos-v4`용) |
| BORE `0001-linux7.3-rc2-bore-7.0.0.patch` | firelzrd/bore-scheduler `575c13bd`, stable | BORE 스케줄러 7.0.0 (`CONFIG_SCHED_BORE`, `/proc/sys/kernel/sched_bore`) |
| `0003-tcp-bbr3-google-bbr-v3-2026-09-16-01.patch` | google/bbr 브랜치 `bbr-v3-2026-09-16-01` (커밋 14개, `git format-patch`) | TCP BBRv3 (`tcp_bbr3`, 이름 `bbr3`) |
| `0004-tcp-DEFAULT_BBR3-sets-DEFAULT_TCP_CONG.patch` | DelayOS | `CONFIG_DEFAULT_BBR3`가 기본값을 `"bbr3"`로 만들게 함 (Google 패치에 빠진 한 줄) |
| `0005-drm-gud-build-gud_connector-with-O2.patch` | DelayOS | -O3에서 `gud_connector.c`의 FORTIFY 검사가 거짓 양성으로 링크를 멈추게 해 이 파일만 -O2로 빌드 |
| `0006-rust-Allow-BTF-generation-with-Rust-LTO.patch` | DelayOS 자체 패치(RUST를 Clang LTO + BTF와 함께 유지) | ThinLTO + BTF 커널에서도 `CONFIG_RUST`를 켤 수 있게 함 (`packages/pahole`의 DelayOS pahole 빌드 필요: Arch pahole에 Alan Derk의 업스트림 dwarf_loader 패치를 더한 것). 없으면 Rust 드라이버(Waydroid용 binder, nova-core)와 DRM 패닉 QR 코드가 빠집니다 |
| `0007-kbuild-rust-support-stabilized-Cprofile-sample-use.patch` | 본선 `1178120c3bed` (Miguel Ojeda, 7.3.x 안정판 대상, 7.3.6에는 아직 없음) | rustc 1.100부터 `-Zprofile-sample-use`가 `-Cprofile-sample-use`로 바뀌어 AutoFDO 프로파일 빌드가 Rust 단계에서 멈추는 문제 수정 |

-O3는 패치 없이 `KCFLAGS=-O3 KRUSTFLAGS=-Copt-level=3`로 줍니다(커널의 -O2 뒤에 붙음). sched-ext, ntsync, futex2(Wine/Proton), MGLRU, amd-pstate는 7.3 본선에 있어 패치가 필요 없습니다. `prepare()`는 설정을 다시 쓴 뒤 DelayOS가 기대하는 옵션(BORE, sched-ext, 1000Hz, 완전 선점, full LTO, BBRv3 기본, zstd 모듈, 모듈 서명, 잠금 강제 안 함, `uname -r` 끝 `-delayos`, 기본 호스트 이름 `delayos`)을 확인하고 하나라도 빠지면 빌드를 멈춥니다.

Clang 커널의 DKMS(nvidia-open 등)는 커널 헤더 패키지 `linux-delayos-headers`가 처리합니다. 외부 모듈에 한해 kbuild `-Werror` 플래그 4개(unknown-warning-option, unused-command-line-argument, strict-prototypes, incompatible-pointer-types)를 경고로 바꾸므로 이를 위한 커널 패치는 필요 없습니다.

그 밖의 옵션·패치에 대한 DelayOS의 선택:

| 옵션 또는 패치 | 선택 | 이유 |
|---|---|---|
| BORE | 유지 (원본: firelzrd) | DelayOS 기본 스케줄러 |
| BBRv3 (`7.3/bbr3` 이식본) | 유지 (원본: google/bbr) | 기본 혼잡 제어. BBRv3는 `bbr3`라는 별도 모듈이라 이전 설정의 `DEFAULT_TCP_CONG="bbr"`은 실제로 BBRv1이었습니다. 이제 `bbr3`가 기본이고 sysctl도 `bbr3`입니다 |
| x86-64 ISA/Zen 4 옵션 (`arch/x86: Add x86_64 ISA and Zen4…`) | 유지 (원본: graysky) | v3/v4/znver4 패키지 |
| `-O3` Kconfig (`Restore CONFIG_OPTIMIZE_FOR_PERFORMANCE_O3`) | 대체 | `KCFLAGS`/`KRUSTFLAGS`로 같은 결과 |
| 추가 커널 조정 묶음 (EEVDF 조정, swappiness 100, readahead 256K, 압축·워터마크 부스트 끔, THP 백그라운드 회수, lru-gen 작업 집합 보호, 분할 잠금 완화 끔, BFQ/mq-deadline 기본) | 제외 | BORE가 EEVDF 조정을 대신하고, 대부분은 DelayOS의 sysctl·tmpfiles·udev 규칙이 이미 같은 값을 줍니다(`vm.swappiness`, `vm.compaction_proactiveness=0`, `vm.watermark_boost_factor=0`, `lru_gen/min_ttl_ms=1000`, `kernel.split_lock_mitigate=0`, `60-ioschedulers.rules`). readahead 크기와 THP 백그라운드 회수는 본선 기본값입니다 |
| ADIOS I/O 스케줄러 | 제외 | DelayOS udev 규칙은 bfq/mq-deadline/kyber만 씁니다 |
| ACS override | 제외 | VFIO 패스스루를 쓰지 않고, EAC 커널은 원래 끕니다 |
| v4l2loopback, VHBA 내장 | 대체 / 제외 | v4l2loopback은 이미지에 `linux-delayos-v4l2loopback`으로 들어갑니다(OBS 가상 카메라, `-nvidia-open`·`-xpadneo`처럼 커널과 함께 빌드). VHBA는 필요하면 `vhba-module-dkms` |
| 비특권 user namespace sysctl, PREEMPT_RT EXPERT 의존 제거, Kconfig.hz 추가 주파수, GCC SMS, LLVM machine pipeliner, 분기 힌트, `list` always_inline, evdev call_rcu, TSC directsync, AMD bus master 검사, Intel 리매핑 NVMe, swap readahead 끔 | 제외 | 본선 기본 동작으로 충분하거나 DelayOS가 쓰지 않는 옵션 |
| NVIDIA open 모듈 수정 | 유지 (로컬 파일, 원 저작자 표기 그대로, 두 커널 모두) | 패키지 안에서 빌드하는 nvidia-open 모듈용. r8125 모듈은 이제 없습니다: 메인라인 r8169가 RTL8125/8126을 구동합니다 |
| `misc/nvidia/*`, `misc/r8125/0001-Remove-rtltool.patch` | 유지 (`misc/nvidia`는 두 커널 모두, r8125는 `linux-delayos-eac`만) | 패키지 안에서 빌드하는 nvidia-open·r8125 모듈용 |

**커널 프로파일 (AutoFDO / Propeller):** Clang이 실제 실행 경로에 맞춰 커널 코드를 배치·인라인하게 하는 프로파일 기반 빌드입니다(참고: https://docs.kernel.org/dev-tools/autofdo.html).

1. **프로파일 수집 (실제 PC):** `sudo tools/profile/delay-kprofile [-m 10..20]`. 분기 기록(AMD Zen 4/5 LBRv2, Zen 3 BRS, Intel LBR)이 되는지 먼저 확인하고(`--check`), 평소 사용과 게임을 하는 동안 커널 샘플만(`:k`) 시스템 전체에서 녹화합니다. 결과 폴더(`~/delay-kprofile-<날짜>`, 라이브 USB에서는 꽂혀 있는 쓰기 가능한 USB)에는 `perf.data.zst`, 커널 버전(`kernel-release.txt`), 빌드 ID, 사용한 이벤트가 들어갑니다. 가상 머신에서는 분기 기록이 없어 쓸 수 없습니다(VMware vPMU 확인: 사이클 샘플은 되지만 `perf record -b` 실패).
2. **vmlinux 보관:** 프로파일은 **그 PC가 실행한 바로 그 커널의 디버그 정보 있는 vmlinux**로만 변환됩니다. `build.sh`와 `repo-build.sh kernel`은 모든 커널(일반, 수준별, EAC)을 `_build_debug=yes`로 빌드하고 `linux-delayos-dbg`(`/usr/src/debug/linux-delayos/vmlinux`)를 ISO/저장소에 넣지 않고 따로 보관합니다: `build.sh`는 `$WORK/../kernel-dbg/`(빌드 VM에서는 `/mnt/work/kernel-dbg/`), `repo-build.sh`는 `$DELAYOS_REPO_STATE/kernel-dbg/`. 이 파일은 지우지 마세요. 7.3.6-3은 보관되지 않았습니다(헤더 패키지의 vmlinux는 strip되어 있고 `src/`는 빌드 뒤 지웠습니다). 7.3.6-3 프로파일을 쓰려면 같은 PKGBUILD·같은 툴체인(clang 23.1.5, rust 1.100, pahole 1:1.32-2)으로 `_build_debug=yes` 빌드를 한 번 더 해서 vmlinux를 다시 만드세요(코드 주소가 같아야 하므로 `perf buildid-list`의 빌드 ID 대신 주소로 확인).
3. **AutoFDO 프로파일 만들기 (빌드 장비):**
   ```
   zstd -d perf.data.zst
   llvm-profgen --kernel --binary=vmlinux --perfdata=perf.data -o kernel.afdo
   ```
   `llvm-profgen`(llvm 패키지)은 분기 기록(`-b`)이 있는 perf.data만 받습니다. 분기 기록 없는 샘플(가상 머신)은 "Invalid perf script input"으로 거부됩니다.
   `--perfdata`는 빌드 장비에 `perf`가 있어야 합니다(없으면 "Perf not found"). 없을 때는 기록한 PC에서 `perf script --show-mmap-events -F ip,brstack -i perf.data > perf.script`로 풀어 와서 `--perfscript=perf.script`로 변환합니다(12-25에 이 방법으로 변환: 10분 기록에서 함수 1,666개, 1.16 MB).
4. **AutoFDO 커널 빌드:** `kernel/linux-delayos/`에 `kernel.afdo`를 두고 `_autofdo=yes _autofdo_profile_name=kernel.afdo makepkg -s` (`CONFIG_AUTOFDO_CLANG`, `CLANG_AUTOFDO_PROFILE`). 다음 프로파일은 이 AutoFDO 커널에서 다시 수집하면 더 정확합니다. 이 옵션은 12-25에 PKGBUILD에 들어갔습니다(그 전에는 이 문서에만 있었습니다). 그날의 시험 빌드(znver4 + 프로파일)는 `make`를 직접 불러 만들었고, `_autofdo=yes makepkg` 경로 자체는 아직 끝까지 돌려 보지 않았습니다. 프로파일을 쓰면 `max96717` 드라이버가 컴파일 검사(`field_prep`)에 걸려서 PKGBUILD가 그 파일 하나만 프로파일 없이 빌드합니다.
   **측정 (12-25, 7800X3D / RTX 4060, 사이버펑크 2077 내장 벤치마크 1080p, 부팅 직후 3회씩):** 일반 커널 94.21 / 93.42 / 93.74 fps, znver4 + AutoFDO 94.35 / 94.60 / 93.19 fps. 평균 차이 0.26 fps로 회차 간 편차(1.4 fps)보다 작습니다: 이득이 확인되지 않았습니다. GPU 사용률 99%인 벤치마크라 CPU가 병목인 경우는 재지 않았습니다.
5. **Propeller (선택, AutoFDO 다음 단계, PKGBUILD에 아직 없음: 아래 `_propeller` 옵션은 계획입니다):** AutoFDO 커널에 `_propeller=yes`로 빌드해 부팅·수집한 perf.data를 Google의 `create_llvm_prof`(https://github.com/google/autofdo, Arch 공식 패키지 없음: 소스 빌드)로 변환합니다.
   ```
   create_llvm_prof --binary=vmlinux --profile=perf.data --format=propeller \
     --propeller_output_module_name --out=propeller_cc_profile.txt --propeller_symorder=propeller_ld_profile.txt
   ```
   두 파일을 PKGBUILD 옆에 두고 `_autofdo=yes _autofdo_profile_name=kernel.afdo _propeller=yes _propeller_profiles=yes makepkg -s`.
6. 이득은 같은 PC에서 프로파일 전/후 커널을 A/B로 재어 확인하고(측정 오차보다 클 때만 채택), 모든 수준(v3/v4/znver4)과 `delayos-sb-general`을 함께 다시 빌드합니다.

**Secure Boot:** `delayos-sb-general`에는 특정 `linux-delayos` 빌드를 서명한 이미지가 들어 있습니다. 그래서 이 패키지는 `linux-delayos=<그 버전>`에 의존하고, `repo-build.sh kernel`은 일반 Secure Boot 키(`$DELAYOS_KEYS`)가 있으면 둘을 함께 빌드합니다. `repo-publish.sh`는 풀의 두 버전이 맞지 않으면 게시하지 않습니다. 키 없이 커널만 게시하면 `delayos-sb-general`이 설치된 PC는 pacman이 커널 업그레이드를 거부합니다(부팅 불가보다 안전한 쪽).

이미 빌드한 커널 패키지(`DelayOS-vm/out/kernels/`)는 다시 컴파일하지 말고 `repo-build.sh import`로 풀에 넣으세요. 이름으로 저장소를 찾습니다. 일반 `linux-delayos`와 `pahole`도 ISO 빌드가 만든 파일(`/home/delaybuilder/linux-delayos/`, `/home/delaybuilder/pahole/`)을 같은 방법으로 넣습니다. chroot 없이 호스트에서 바로 빌드하려면(이전 `kbuild.sh`와 같은 방식) `repo-build.sh --no-chroot --level v3,v4,znver4 kernel`입니다.

**새 빌드 장비에서 ISO 다시 만들기:** 커널 패키지가 없는 장비(새 VM, 지운 작업 디스크)에서 `build.sh`는 커널을 다시 컴파일하지 않고 게시된 `[delayos]` 저장소에서 `linux-delayos`, `linux-delayos-headers`, 미리 빌드된 모듈(`-nvidia-open`, `-xpadneo`, `-v4l2loopback`), `pahole`을 받아 씁니다(`tools/repo-fetch.sh`: 저장소 DB의 SHA-256과 저장소 키 서명을 확인). `delayos-sb-general`도 게시된 것이 바로 그 커널 이미지로 만든 것이면(버전과 서명 전 이미지의 SHA-256이 같으면) 그대로 쓰므로, **Secure Boot 서명 키 없이** Secure Boot에서 부팅되는 ISO를 다시 만들 수 있습니다. 기본값(`DELAYOS_KERNEL_FROM_REPO=auto`)은 저장소의 버전이 `kernel/linux-delayos/PKGBUILD`와 같을 때만 받고, `=1`이면 PKGBUILD가 앞서 있어도 게시된 버전을 쓰고, `=0`이면 항상 컴파일합니다. `DELAYOS_SBG_FROM_REPO=0`은 항상 이 장비의 키로 다시 서명합니다.

**커널과 함께 빌드하는 모듈 (18차):** `linux-delayos`(와 CPU 수준별 빌드)는 `<커널>-nvidia-open`, `<커널>-xpadneo`, `<커널>-v4l2loopback`도 만들고, 그 빌드의 모듈 키로 서명합니다. 그래서 이미지에는 DKMS·커널 헤더·컴파일러가 필요 없고 NVIDIA 드라이버도 아예 들어가지 않습니다: NVIDIA GPU가 있는 PC에서 `delay-gpu-setup`이 `[delayos]`에서 설치합니다. `tools/repo-build.sh kernel`은 커널 버전마다 NVIDIA 버전을 한 번 정하고(일반 커널을 빌드할 때 Arch `extra/nvidia-utils`의 버전, 같은 커널 버전의 모든 수준은 같은 버전), 그 버전의 Arch 서명 패키지 `nvidia-utils`, `opencl-nvidia`, `nvidia-settings`, `lib32-nvidia-utils`, `lib32-opencl-nvidia`를 `[delayos]`에 넣습니다. `[delayos]`가 Arch 저장소보다 위에 있어서 사용자는 다음 커널 빌드가 둘을 함께 올릴 때까지 모듈과 정확히 같은 사용자 공간을 받습니다. `build.sh`는 `linux-delayos-eac`도 같은 버전으로 빌드합니다.

`linux-delayos-eac`와 `delayos-sb-signed`는 아직 저장소에 넣지 않았습니다(ISO에 실려 가는 지금 방식 그대로). 안티치트 키로 서명해야 하고 NVIDIA 드라이버 버전에 묶여 있어 별도 작업입니다.

### 3. Proton (`proton-delayos`)

소스는 Valve의 Proton(github.com/ValveSoftware/Proton, 태그 `proton-11.0-3`)이고 DelayOS 플래그로 빌드합니다. 업스트림 문서(`BUILDING.md`)대로 Valve의 Proton SDK 컨테이너(Steam Linux Runtime) 안에서 podman으로 빌드합니다: `packages/proton-delayos/build-proton.sh`. makepkg는 결과물(`redist`)을 `/usr/share/steam/compatibilitytools.d/proton-delayos`로 포장만 합니다. 재포장(repack) 모드는 없어졌고, FSR4/XeSS "업그레이드" 변수는 GE-Proton에서만 적용됩니다.

- 필요한 것: 소스 약 15GB, 빌드 트리 약 40GB, SDK 이미지 약 6GB, 합쳐 60GB 이상의 빈 디스크. Wine을 64비트와 32비트로 두 번, DXVK, vkd3d-proton, GStreamer, FFmpeg을 컴파일합니다.
- 우리 VM에서의 예상: 첫 빌드 4~6시간. RAM 10GB는 최소선이어서 스크립트가 작업 수를 RAM/1.5GB로 제한합니다(8코어 중 6개). 스왑이 있어야 합니다. 24 vCPU, 24 GB 빌드 VM(작업 15개)에서 실측: 첫 빌드 60분, ccache가 있으면 25~50분.
- 소스 빌드가 기본입니다(2026-12-01 실측). 소스는 Valve의 `ValveSoftware/Proton` 태그 `proton-11.0-3`이며 빌드 정보는 설치된 `delayos-build.txt`에 남습니다. `[delayos]`의 `proton-delayos`는 `-O3 -march=nocona -mtune=core-avx2`로 빌드합니다(모든 64비트 CPU. x86-64-v3, znver5, LTO와의 A/B 수치는 [gaming-performance.md](gaming-performance.md)의 "Proton 빌드 플래그"). 수준별 빌드 두 가지는 `--level`로 만들 수 있지만 기본으로는 만들거나 게시하지 않습니다(Zen 5에서 generic 대비 힙 −2%, 나머지 동일): `proton-delayos-znver4`(`-march=znver4 -mtune=znver4`, `[delayos-znver4]`, Zen 4/5), `proton-delayos-znver5`(`-march=znver5 -mtune=znver5`, `[delayos-znver5]`, Zen 5 전용). 모두 같은 경로와 같은 도구 이름 `proton-delayos`로 설치되고 서로 충돌하므로 `delay-steam-compat`와 Steam은 그대로 씁니다. `delay-cpu-opt`는 CPU 수준이 znver5이면 `proton-delayos-znver5`로(켜진 저장소에 Zen 5 빌드가 없으면 `proton-delayos-znver4`로), znver4이면 `proton-delayos-znver4`로 바꿉니다. 컴파일러가 GCC일 때 업스트림 Makefile이 `-mno-avx -mno-avx2 -mno-avx512f`를 덧붙이므로 이득은 BMI/BMI2와 스케줄링 모델 쪽이고 256비트 벡터 코드가 아닙니다. SDK의 rustc가 `-Ctarget-cpu=znver4`에서 죽어서 Rust 코드는 znver4에서도 x86-64-v3로 컴파일합니다.
- 텍스트 음성(OpenFST, VOSK, Kaldi, Piper)은 뺐습니다(`--without-tts`, `PROTON_TTS=1`로 켬): Piper가 받는 onnxruntime 1.14.1 주소(github.com/microsoft/onnxruntime)가 2026-12-01에 404였습니다. 설치 크기는 재포장본 1.69GB에서 1.59GB로, 패키지는 545MB에서 504MB로 줄었습니다.
- (18라운드) 패키지 다이어트. 11.0-20261015 트리(1612 MiB)에서 측정했습니다. `package()`가 wine-mono의 `lib/mono/*-api` 폴더(98 MiB)를 지웁니다. 컴파일러가 .NET 버전을 맞출 때 쓰는 참조용 어셈블리이고, 런타임은 이 파일을 실행하지 않습니다. 프로그램은 `gac/`와 `4.5/`에서 실행됩니다. 그다음 내용이 같은 파일을 하드 링크로 합칩니다(`hardlink --ignore-time`). `default_pfx/`에는 `lib/`의 DLL 사본이 있고, gecko에도 같은 파일이 반복되며, `vrclient.so`와 `vrclient_x64.so`는 같은 파일입니다. 둘을 합쳐 113 MiB가 줄어 1499 MiB가 됩니다(위의 텍스트 음성 제외분과 별도). 링크는 `rsync -aH`로 유지됩니다. Proton은 이 파일을 각 프리픽스로 복사하거나 링크하고, pacman은 읽기 전용으로 설치하므로, 다른 이름을 통해 공유 파일이 바뀌는 일은 없습니다.
- (18라운드) 빌드 시간. `PROTON_CCACHE=1`(기본)이면 업스트림의 `--enable-ccache`를 쓰고, 캐시는 `$PROTON_WORK/ccache`(최대 12 GB, 압축)에 둡니다. 같은 수준·같은 최적화 단계를 다시 빌드하거나 실패 후 재시도할 때 4~6시간을 처음부터 다시 하지 않고 바뀐 부분만 컴파일합니다. 빈 공간이 75 GB보다 적으면 쓰지 않습니다.
- 일부러 남긴 것: 추가 구성요소(`dxvk-sarek`은 Vulkan 1.3 + descriptor indexing이 없는 GPU에서 자동으로 쓰여 오래된 GPU가 계속 돌아갑니다. d7vk, 저지연 DXVK/vkd3d, vkBasalt, pyroveil, Discord 브리지는 게임별 옵션), wine-gecko와 wine-mono 자체(런처와 .NET 게임), 글꼴, 32비트 Unix 쪽(`--enable-wow64`로 뺄 수 있지만 모든 32비트 게임이 WoW64 변환을 거치게 되고, 여기서는 검증하지 않았습니다).
- 실측(Ryzen 9 9950X3D, VMware, plink.exe -V 콜드 스타트, 교차 A/B 16회): 재포장 중앙값 1143ms, v3 1144ms, znver4 1148ms. 시작 시간 차이는 없습니다(오차 범위).
- `delay-steam-compat`의 우선순위: `proton-delayos` → 최신 GE-Proton.

### 4. 수준별 선별 재빌드 (`packages/repo/curated.list`)

| 패키지 | 이유 |
|---|---|
| `zstd`, `lz4` | 패키지 설치, btrfs/zram 압축, 게임 자산 로딩 |
| `mesa`, `lib32-mesa` | RADV, ANV, radeonsi, iris, llvmpipe. `vulkan-radeon` 등은 mesa의 분할 패키지라 함께 나옵니다 |
| `qt6-base`, `qt6-declarative`, `kwin` | 데스크톱의 모든 프레임 |
| `pipewire`, `ffmpeg` | 오디오 믹싱, 소프트웨어 디코딩 |
| `sdl2-compat`, `sdl3`, `gamemode`, `mangohud` | 게임 라이브러리와 도구 |
| `python` | DelayOS 앱 시작 시간 |

넣지 않은 것:

- `glibc`, `gcc`, `llvm`: 잘못되면 시스템 전체가 망가지고, glibc는 이미 실행 중에 CPU별 구현을 고릅니다(IFUNC).
- `wine`, `dxvk`, `vkd3d`: 게임은 Proton 안의 것을 씁니다.
- `plasma-workspace`: Qt와 KWin에 비해 뜨거운 경로가 적고 KDE 릴리스마다 다시 빌드해야 합니다.

빌드 방식:

- Arch의 PKGBUILD를 그대로 씁니다. `gitlab.archlinux.org/archlinux/packaging/packages/<이름>`에서 Arch 저장소에 지금 있는 버전의 태그를 체크아웃합니다.
- devtools의 깨끗한 chroot(`makechrootpkg -c`)에서 빌드합니다. chroot의 `pacman.conf`에는 우리 풀이 맨 위에 있어서 `qt6-declarative`는 우리 `qt6-base`를 상대로 빌드됩니다. `curated.list`의 순서가 빌드 순서입니다.
- `makepkg.conf`는 수준별로 생성합니다(`tools/repo-common.sh`의 `gen_makepkg_conf`). 값은 다음과 같습니다: `-O3`, Arch의 보안 플래그, `-flto=auto`, 프레임 포인터 없음, 디버그 패키지 없음, v3 이상에 `-mpclmul`과 `GOAMD64`, Rust `target-cpu`.
- `CARCH`는 `x86_64` 그대로 두고 패키지에 찍히는 아키텍처만 바꿉니다. 여기서는 생성한 `makepkg.conf`가 makepkg의 `get_pkg_arch` 함수를 다시 정의합니다. makepkg가 바뀌어 이 방법이 통하지 않게 되면 `repo-build.sh`가 빌드 결과의 아키텍처를 확인하다가 멈춥니다.
- 소스의 PGP 서명 검사는 건너뜁니다(`--skippgpcheck`). 체크섬은 Arch의 PKGBUILD에 고정된 값으로 검사합니다.

**버전 규칙:** `pkgrel`에 `.1`을 붙입니다(`1.5.7-2` → `1.5.7-2.1`, 같은 버전을 다시 빌드하면 `.2`). pacman의 비교에서 Arch의 같은 릴리스보다 크고 다음 릴리스보다 작습니다. `.delayos1` 같은 글자 접미사는 쓸 수 없습니다. pacman은 글자로 끝나는 쪽을 더 **낮은** 버전으로 보기 때문에(`2.delayos1` < `2`) 저장소를 켠 직후 Arch 빌드가 "더 새것"으로 남습니다. DelayOS 빌드는 아키텍처(`x86_64_v3`)와 Packager(`DelayOS Build`)로 구분합니다.

**업데이트 정책:** 수준 저장소가 `[core]` 위에 있으므로, 그 안에 패키지가 있는 동안에는 Arch에 새 릴리스가 나와도 pacman은 우리 것을 씁니다. 오래된 재빌드는 사용자를 붙잡아 둡니다. 그래서:

1. `tools/repo-update.sh`가 Arch 버전과 풀 버전을 비교해 바뀐 것만 다시 빌드합니다.
2. 재빌드가 **실패하면** 그 오래된 패키지를 수준 저장소에서 빼 버립니다. 해당 PC는 다음 `pacman -Syu`에서 Arch의 새 빌드를 받습니다.
3. 따라서 `repo-update.sh`를 주기적으로(권장: 매일 한 번, 적어도 `pacman -Syu`를 권하기 전에) 돌려야 합니다.

## 빌드와 게시

모두 빌드 VM(Arch)에서 root로 실행합니다. 상태는 `/var/lib/delayos-repo`(`DELAYOS_REPO_STATE`)에 있습니다: `pool/<저장소>/`(게시할 파일과 DB), `chroot/<수준>/`, `work/`, `conf/`.

```bash
# 한 번만: 저장소 키 (Windows 호스트의 Git Bash에서)
tools/make-delayos-repo-key.sh "C:\Users\<사용자>\Documents\delayos-keys\repo"
#   -> packages/delayos-keyring/ 의 공개 키 3개를 커밋
#   -> delayos-repo-signing.asc 를 빌드 VM의 /root/delayos-keys/repo/ 로 복사

# 빌드
sudo tools/repo-build.sh content                      # delayos-* (1분)
sudo tools/repo-build.sh pahole kernel                # linux-delayos (+ delayos-sb-general)
sudo tools/repo-build.sh --level v3 kernel curated    # linux-delayos-v3 + 선별 재빌드
sudo tools/repo-build.sh --level v3 pkg:zstd          # 패키지 하나
sudo tools/repo-build.sh proton                       # 몇 시간
sudo tools/repo-build.sh import /path/linux-delayos-v3-*.pkg.tar.zst   # 다른 곳에서 이미 빌드한 패키지를 풀에 넣기
sudo tools/repo-build.sh list                         # 풀에 든 것

# 게시 (키와 토큰은 실행할 때만 환경 변수로)
sudo DELAYOS_REPO_KEY=/root/delayos-keys/repo/delayos-repo-signing.asc tools/repo-publish.sh --dry-run
sudo DELAYOS_REPO_KEY=/root/delayos-keys/repo/delayos-repo-signing.asc GITHUB_TOKEN=... tools/repo-publish.sh

# 유지
sudo tools/repo-update.sh --check                     # 무엇이 오래됐는지만
sudo DELAYOS_REPO_KEY=... GITHUB_TOKEN=... tools/repo-update.sh --publish
```

토큰은 `delayoslinux/delayos`에 대한 Contents 읽기/쓰기 권한의 fine-grained 토큰이면 됩니다. 게시 순서는 패키지와 서명, 그다음 DB, 마지막으로 DB가 더 이상 가리키지 않는 파일 삭제입니다. 클라이언트가 없는 파일을 가리키는 DB를 받는 일이 없습니다.

### 예상 빌드 시간 (빌드 VM: 8 vCPU, RAM 10GB)

| 대상 | 시간 | 근거 |
|---|---|---|
| `delayos-*` 8개 | 약 1분 | 테스트 VM(4 vCPU)에서 측정: 20초 |
| `linux-delayos` 하나 | 40~45분 | 빌드 VM의 이전 빌드 기록(clang ThinLTO, 전체 설정) |
| 커널 4종 | 약 3시간 | 위의 4배 |
| `zstd` (v3) | 38초(테스트 제외, chroot가 이미 있을 때). chroot를 처음 만들 때 3분 추가. 테스트 포함은 15분 이상 | 테스트 VM(4 vCPU)에서 측정 |
| `mesa` + `lib32-mesa` | 수준당 30~45분 | 추정 |
| `qt6-base` + `qt6-declarative` | 수준당 50~70분 | 추정 |
| `kwin`, `pipewire`, `ffmpeg`, 나머지 | 수준당 40~60분 | 추정 |
| `python` (PGO+LTO, 테스트 제외) | 수준당 20~30분 | 추정 |
| 선별 목록 전체 | 수준당 2.5~3.5시간, 3수준 8~10시간 | 추정 |
| `proton-delayos` | 60분(24 vCPU, 24 GB), 디스크 60GB | 2026-12-06 실측 |

"추정"은 실제로 돌려 보지 않은 값입니다. 첫 전체 빌드(커널 4 + 선별 3수준 + Proton)는 15~20시간으로 잡으세요. 이후에는 Arch에서 바뀐 패키지만 다시 빌드합니다. Mesa, Qt, KWin은 한 달에 여러 번 올라옵니다.

### GitHub Actions

`.github/workflows/packages.yml`은 `profile/airootfs`나 `packages/delayos-*`가 바뀐 푸시마다 `delayos-*` 패키지를 Arch 컨테이너에서 빌드합니다. 저장소 시크릿 `DELAYOS_REPO_SIGNING_KEY`(서명 보조 키의 내용)가 있으면 `[delayos]`에 게시하고, 없으면 빌드 결과만 아티팩트로 남깁니다. 커널, Mesa, Qt, Proton은 무료 러너(4 vCPU, 디스크 14GB, 6시간 제한)에서 빌드하지 않습니다.

시크릿에 서명 키를 두면 그 저장소에 쓰기 권한이 있는 워크플로가 패키지에 서명할 수 있게 됩니다. 원하지 않으면 시크릿을 만들지 말고 빌드 VM에서만 게시하세요.

## 클라이언트 쪽 (`delay-cpu-opt`)

- `delay-cpu-opt repo-setup`: `[delayos]` 블록을 넣고 키를 확인합니다. 설치할 때 한 번 실행됩니다.
- `delay-cpu-opt enable`: 기본 소스가 `delayos`입니다. CPU가 지원하는 수준의 저장소가 게시되어 있는지 확인하고(Zen 5는 znver5 → znver4 → v4 → v3, 그 밖에는 znver4 → v4 → v3 순으로 내려가며 찾음) 수준 블록을 넣은 뒤 `pacman -Syu`를 실행합니다. 게시된 수준이 없으면 아무것도 바꾸지 않고 종료 코드 3으로 끝납니다.
- `delay-cpu-opt enable --source delayos`: 여전히 받아들입니다(기본값). DelayOS 자체 수준별 저장소(`[delayos-v3]`, `[delayos-v4]`, `[delayos-znver4]`, `[delayos-znver5]`)만 쓰고, 외부 저장소·키·키링은 다루지 않습니다.
- `delay-cpu-opt disable`: 수준 블록을 지우고 아키텍처가 `x86_64_v3/v4`인 패키지를 Arch 빌드로 되돌립니다. `[delayos]`는 그대로 둡니다.

## 위험과 한계

- **키를 잃으면** 사용자 PC가 업데이트를 받지 못합니다. 주 키는 오프라인 백업이 필수입니다. 서명 보조 키가 새면 주 키로 폐기하고 새 보조 키를 만든 뒤 `delayos-keyring`을 올립니다.
- **한 사람, 한 VM:** 재빌드가 밀리면 수준 저장소 사용자는 Mesa나 Qt의 보안 수정이 늦어집니다. 위의 "실패하면 뺀다" 규칙이 최악의 경우를 막지만, `repo-update.sh`를 아예 돌리지 않는 경우는 막지 못합니다.
- **부분 업그레이드 위험:** Arch가 `qt6-base`를 올렸는데 우리 재빌드가 아직 이전 버전이면, 수준 저장소 사용자는 Arch의 새 `qt6-*` 나머지와 우리의 옛 `qt6-base`를 함께 갖게 됩니다. Qt는 비공개 API 버전을 검사하므로 이 상태에서 Plasma가 뜨지 않을 수 있습니다. Qt와 KWin은 Arch에 올라온 날 다시 빌드하거나, 그럴 수 없으면 목록에서 빼는 것이 맞습니다.
- **GitHub 의존:** 릴리스 다운로드가 막히거나 계정에 문제가 생기면 저장소 전체가 멈춥니다. 미러 목록 패키지에 `Server` 줄을 추가하면 다른 호스트를 함께 쓸 수 있습니다.
- **`get_pkg_arch` 재정의**는 makepkg 내부 함수에 기대고 있습니다. pacman 대규모 업데이트 뒤에는 `repo-build.sh --level v3 pkg:zstd`로 먼저 확인하세요.
- **v4/znver4 빌드에는 AVX-512가 있는 빌드 호스트가 필요합니다**(테스트와 빌드 중 실행되는 도구 때문). 지금 호스트(Zen 5)는 됩니다.
- **`/usr/local/bin`과 `/etc/systemd/system`, `/etc/pacman.d/hooks`에 패키지 파일이 있습니다.** Arch 패키징 지침과는 다르지만, 다른 스크립트와 유닛이 이 경로를 참조하고 있어 옮기지 않았습니다.
