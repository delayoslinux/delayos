# 안티치트 모드 (Easy Anti-Cheat Linux v2)

Epic은 2026년 10월 14일에 Easy Anti-Cheat(EAC) Linux v2를 발표했습니다. EAC v2 게임은 PC가 아래 8가지 조건을 모두 갖춰야 실행됩니다. 조건이 맞지 않으면 게임이 오류 메시지를 띄우고 끝납니다. 계정이 정지되지는 않습니다.

DelayOS는 이 조건을 갖춘 별도 부팅 항목 **"DelayOS (안티치트 모드)"**를 제공합니다. 평소에는 지금처럼 일반 모드(`linux-delayos`)로 쓰고, EAC 게임을 할 때만 안티치트 모드로 부팅하면 됩니다.

> **아직 남은 한 가지 (DelayOS가 해결할 일):** EAC는 Epic이 승인한 "잘 알려진 키"로 서명된 커널만 받아들입니다. 지금 승인된 키는 Canonical(Ubuntu), Fedora, Universal Blue, Debian, openSUSE, SUSE, Rocky Linux, AlmaLinux, Microsoft UEFI CA입니다. DelayOS 키는 Epic에 승인을 요청한 상태입니다(linux-gaming@epicgames.com). **승인 전까지는 아래 설정을 모두 마쳐도 EAC 게임이 실행을 거부합니다.** 설정 앱의 "앱 지원 → 안티치트 (EAC Linux v2)" 카드에 승인 상태가 표시됩니다. 그동안은 일반 모드(`linux-delayos`)로 다른 게임을 그대로 즐기세요.
>
> **기다리지 않는 방법:** CachyOS가 서명한 EAC 커널을 수정 없이 그대로 쓰는 두 번째 방식이 있습니다. 아래 ["CachyOS 서명 커널 방식"](#cachyos-서명-커널-방식)을 보세요.


## 권장: CachyOS의 Epic 승인 키로 설정 (`delay-eac cachyos`)

Epic은 새 배포판의 자체 키를 승인하지 않는다고 합니다(`linux-delayos-eac`는 Epic이 모르는 키라서 EAC 게임이 거부됩니다). 그래서 Epic이 이미 승인한 CachyOS의 키를 씁니다([CachyOS 위키](https://wiki.cachyos.org/configuration/easy_anti_cheat/)).

```bash
sudo delay-eac cachyos          # (= setup --cachyos) CachyOS 키로 검증한 패키지를 따로 받음(/etc/pacman.conf는 그대로) -> CachyOS EAC CA를 Secure Boot db에 등록 -> linux-cachyos-eac + 서명된 systemd-boot 설치 -> EAC 부팅 항목
sudo delay-eac cachyos boot     # 안티치트 모드로 한 번 재부팅 (끝나면 다음 부팅은 일반 모드)
sudo delay-eac cachyos status   # 조건 확인
```

- 일반 부팅(`linux-delayos`)은 그대로입니다. 포트나이트 할 때만 EAC 항목으로 부팅합니다.
- 이 방식은 Secure Boot db에 `CachyOS EAC CA`를 추가합니다. Windows와 같이 쓰면 BitLocker가 복구 키를 물을 수 있으니 복구 키를 먼저 확인하세요.
- CachyOS `eac-setup`/`eac-status`의 절차를 `delay-eac` 안에 그대로 옮겼습니다(스크립트 자체는 넣지 않음: `eac-setup`은 GRUB을 `--disable-shim-lock`으로 다시 설치해 DelayOS 부트로더를 덮어씁니다). CachyOS 서명 커널·systemd-boot는 바이트 그대로 쓰고 다시 서명하지 않습니다.
- 이 PC의 VMware에서는 펌웨어 키 등록과 Epic 검사를 확인할 수 없습니다. 실제 PC에서만 검증됩니다.

## 무엇이 준비되어 있나요

| Epic 요구 사항 | DelayOS에서 |
|---|---|
| 1. 커널과 모든 커널 모듈이 잘 알려진 키로 서명됨 | `linux-delayos-eac` 커널: 커널 이미지와 모든 모듈(NVIDIA 오픈 모듈, r8125 포함)을 DelayOS 키로 서명합니다. 서명 없는 모듈은 로드되지 않습니다. |
| 2. TPM 2.0 | PC 기능입니다. BIOS에서 켭니다. |
| 3. Secure Boot, 부팅 체인에 잘 알려진 키만 | Microsoft 서명 shim → DelayOS 서명 GRUB(또는 systemd-boot) → DelayOS 서명 커널. DelayOS 인증서는 MOK로 등록합니다. |
| 4. 측정 부팅(Measured Boot) | 펌웨어와 GRUB(tpm 모듈) / systemd-boot가 TPM에 기록합니다. |
| 5. IOMMU 켜짐, 통과(passthrough) 모드 아님 | 커널 기본값과 부팅 옵션 `iommu.passthrough=0 intel_iommu=on`. BIOS에서도 켜야 합니다. 휴대용 게임기(Steam Deck, ROG Ally 등)는 필요 없습니다. |
| 6. 커널 잠금(lockdown) 무결성 모드 | 커널 설정과 부팅 옵션 `lockdown=integrity` |
| 7. kexec 차단 | 부팅 옵션 `sysctl.kernel.kexec_load_disabled=1` |
| 8. BPF LSM 동작 | 부팅 옵션 `lsm=landlock,lockdown,yama,integrity,bpf` |

EAC는 커널 모듈을 설치하지 않습니다. 게임을 처음 실행하면 게임이 EAC 시스템 서비스(systemd) 설치를 묻고, 이 서비스는 EAC 게임이 실행 중일 때만 동작합니다.

## 설정 방법

### 1. 안티치트 모드 설치

설정 앱 → 앱 지원 → 안티치트 (EAC Linux v2) → **설정**을 누르거나, 터미널(Konsole)에서:

```bash
delay-eac setup
```

관리자 비밀번호를 물은 뒤 다음을 자동으로 합니다.

- `linux-delayos-eac` 커널 설치 (NVIDIA 그래픽카드가 있으면 `linux-delayos-eac-nvidia-open`도)
- Microsoft 서명 shim과 DelayOS 서명 부트로더를 EFI 파티션(`EFI/DELAYOS_SB`)에 설치하고 UEFI 부팅 항목 "DelayOS Secure Boot"를 맨 앞에 추가
- 부팅 메뉴에 **"DelayOS (안티치트 모드)"** 추가 (GRUB / systemd-boot)
- DelayOS 인증서를 MOK로 등록 요청. 이때 **일회용 비밀번호**를 정합니다 (숫자와 영문 소문자 권장, 다음 재부팅 때 한 번만 씁니다).

### 2. 재부팅하고 인증서 등록 (한 번만)

재부팅하면 파란 화면(MokManager)이 나타납니다. 10초 안에 아무 키나 누르고:

**Enroll MOK → Continue → Yes → 비밀번호 입력 → Reboot**

### 3. BIOS 설정 (한 번만)

부팅 중 `Del` 또는 `F2`로 BIOS에 들어가서:

- **Secure Boot 켜기.** OS 유형은 "Windows UEFI 모드"로 둡니다. "Microsoft 3rd-party UEFI CA 허용(Allow Microsoft 3rd Party UEFI CA)" 같은 항목이 있으면 켭니다(최신 Windows 11 노트북에서 꺼져 있는 경우가 많습니다).
- **TPM 2.0 켜기.** Intel은 "PTT", AMD는 "fTPM"입니다.
- **IOMMU 켜기.** Intel은 "VT-d", AMD는 "AMD-Vi" 또는 "IOMMU: Enabled"입니다.
- MSI 메인보드는 "Secure Boot Preset"을 "Maximum Security"로 설정합니다(오래된 펌웨어는 "Image Execution Policy"를 "Deny Execute"로).
- Secure Boot를 켠 뒤 부팅이 안 되면 BIOS를 최신 버전으로 업데이트하세요. 2026년 이후 shim은 "Microsoft UEFI CA 2023"으로 서명되어 있어, 이 인증서가 없는 오래된 펌웨어에서는 부팅되지 않을 수 있습니다(Windows 업데이트나 BIOS 업데이트로 추가됩니다).

### 4. 안티치트 모드로 부팅

부팅 메뉴에서 **"DelayOS (안티치트 모드)"**를 고릅니다. 바로 다시 시작하려면 `delay-eac boot`(또는 설정 앱의 버튼)를 씁니다. 고급 메뉴(Advanced options)에 보이는 `linux-delayos-eac` 항목은 필요한 부팅 옵션이 없어서 EAC 검사를 통과하지 못합니다.

### 5. 확인

```bash
delay-eac status
```

8가지 조건을 하나씩 "충족 / 미충족 / 부팅 후"로 보여 줍니다. 설정 앱의 카드도 같은 결과를 보여 줍니다.

## 안티치트 모드에서 달라지는 점

- 최대 절전(하이버네이션)을 쓸 수 없습니다. 절전(Suspend)은 됩니다.
- 일반 커널용으로 빌드된 모듈(`linux-delayos-xpadneo`, `-v4l2loopback`)과 서명되지 않은 DKMS 모듈(VirtualBox/VMware 호스트 모듈 등)은 로드되지 않습니다. Xbox 컨트롤러는 커널 기본 드라이버로 동작합니다.
- `/dev/mem`, MSR 쓰기를 쓰는 언더볼트/튜닝 도구는 동작하지 않습니다.
- 일반 모드(`linux-delayos`)는 아무것도 바뀌지 않습니다. 다만 **Secure Boot를 켜면 DelayOS 서명 항목(안티치트 모드)과 Windows만 부팅됩니다.** 일반 모드와 `linux-lts`는 커널 잠금이 없는 커널이라 DelayOS 키로 서명하지 않으며, Secure Boot를 끈 상태에서만 부팅됩니다. Secure Boot가 켜져 있으면 GRUB이 안티치트 모드를 자동으로 기본 항목으로 고릅니다. 안티치트 모드는 평소 용도로 써도 괜찮습니다(NVIDIA 드라이버, 유선랜 r8125 포함).
- **Epic 승인 전에는 Secure Boot를 켤 필요가 없습니다.** 승인 전에는 EAC 게임이 어차피 실행되지 않으므로, 지금처럼 Secure Boot를 끈 채 일반 모드(`linux-delayos`)로 모든 게임을 하세요. 설치와 인증서 등록은 미리 해 두어도 됩니다.
- NVIDIA: 안티치트 모드의 NVIDIA 모듈은 시스템의 `nvidia-utils`와 버전이 정확히 같아야 합니다. DelayOS 업데이트로 함께 갱신됩니다.


## 포트나이트 (Epic Games Launcher)

Epic은 2026년 12월 2일 Linux용 새 런처(Preview)를 AppImage로 배포합니다(https://launcher.epicgames.com). 포트나이트는 이 런처에서 설치하며 Proton으로 실행됩니다. DelayOS에서는 관리자 권한 없이:

```bash
delay-eac launcher          # 내려받기·설치 (~/.local/share/delayos/epic, 앱 메뉴에 '에픽게임즈 런처' 추가)
delay-eac launcher --run    # 설치 후 바로 실행
```

런처 설치는 Epic의 키 승인과 무관합니다. 포트나이트(EAC v2)는 위 8가지 조건과 Epic이 아는 키로 서명된 커널로 부팅했을 때만 실행됩니다(2026-12-02 Epic 공지: Secure Boot `enabled with a key we recognize`).

## 되돌리기

- 부팅 메뉴에서 일반 항목을 고르면 그대로 일반 모드입니다.
- 안티치트 항목을 지우려면: `sudo rm /etc/grub.d/42_delayos-eac && sudo grub-mkconfig -o /boot/grub/grub.cfg` (systemd-boot는 `/boot/loader/entries/delayos-eac.conf` 삭제), 커널은 `sudo pacman -Rns linux-delayos-eac`.
- DelayOS 인증서 등록 해제: `sudo mokutil --delete /usr/share/delayos/secureboot/delayos-sb-ca.cer` 후 재부팅해서 MokManager에서 승인.

## CachyOS 서명 커널 방식

안티치트 모드는 두 가지 방식이 있습니다. 설정 앱의 안티치트 카드에서 **방식**을 고릅니다.

| 방식 | 커널 | 서명한 곳 | Epic |
|---|---|---|---|
| **CachyOS 서명 커널 (Epic 협력 배포판)** | CachyOS의 `linux-cachyos-eac` | CachyOS (CachyOS EAC CA) | Epic은 EAC Linux v2로 Fortnite를 Linux에 내놓으며 "Bazzite, CachyOS, Fedora, Nobara, Omarchy, Ubuntu의 관리자들이 피드백을 주었다"고 밝혔습니다. 다만 CachyOS 키가 "잘 알려진 키" 목록에 있다고 Epic 문서에 따로 적혀 있지는 않습니다. 실행 여부는 최종적으로 게임의 EAC가 판단합니다. |
| DelayOS 키 (Epic 승인 대기) | DelayOS의 `linux-delayos-eac` | DelayOS | 승인 대기 중 (위 설명) |

CachyOS 방식은 CachyOS가 만든 커널과 부트로더를 **한 바이트도 바꾸지 않고** 씁니다. DelayOS는 CachyOS 파일을 다시 서명하거나 고치지 않으며, CachyOS의 키를 가지고 있지도 않습니다. 패키지는 CachyOS 저장소에서 받고, 설치 전에 CachyOS 패키지 서명 키(지문 `882D CFE4 8E20 51D4 8E25 62AB F3B6 0748 8DB3 5A47`, DelayOS에 고정되어 있음)로 서명을 확인합니다.

### 부팅 순서

```
펌웨어 (Secure Boot: db에 Microsoft 키 + 내 키 + CachyOS EAC CA)
  └─ 펌웨어 항목 "CachyOS EAC"  (BootNext로 한 번만 선택)
       └─ \EFI\cachyos-eac\systemd-bootx64.efi   CachyOS 서명 systemd-boot (메뉴 없이 바로)
            └─ /<machine-id>/linux-cachyos-eac/vmlinuz + initramfs   CachyOS 서명 커널 (EFI 파티션에 있음)
                 옵션: 평소 부팅 옵션(root= 등) + lockdown=integrity lsm=landlock,lockdown,yama,integrity,bpf
                       iommu.passthrough=0 module.sig_enforce=1 sysctl.kernel.kexec_load_disabled=1
                       (+ Intel CPU이면 intel_iommu=on)
```

평소에는 지금처럼 GRUB이 일반 DelayOS(`linux-delayos`)를 시작합니다. "CachyOS EAC" 항목은 부팅 순서(BootOrder)에 넣지 않고, **EAC 게임을 할 때만 한 번** 선택합니다(BootNext). 그다음 재부팅은 다시 GRUB입니다. CachyOS EAC 커널은 `/boot`에 두지 않아 GRUB 메뉴에 나오지 않습니다(GRUB으로 시작하면 EAC 옵션 없이 부팅되어 조건을 채우지 못하므로).

### 설정

설정 앱 → 앱 지원 → 안티치트 (EAC Linux v2) → 방식 **"CachyOS 서명 커널"** → **안티치트 모드 설정**, 또는:

```bash
delay-eac setup --cachyos
```

하는 일 (CachyOS 위키의 Easy Anti-Cheat 절차와 같습니다):

1. CachyOS 저장소에서 `linux-cachyos-eac`, `cachyos-eac-signing-key`(CA 인증서)와, 필요하면 `linux-cachyos-eac-nvidia-open`(NVIDIA Turing 이상) / `linux-cachyos-eac-nvidia-580xx`(Maxwell·Pascal·Volta) / `linux-cachyos-eac-r8125`(Realtek 2.5G 유선랜)를 받아 서명을 확인하고 `pacman -U`로 설치합니다. `linux-cachyos-eac-headers`는 설치하지 않습니다(DKMS가 서명 없는 모듈을 만들지 않도록).
   - CachyOS 저장소는 `/etc/pacman.conf`에 추가하지 않습니다. 그래서 `pacman -Syu`가 DelayOS/Arch 패키지를 CachyOS 것으로 바꾸는 일은 없습니다. 의존성(coreutils, kmod, mkinitcpio, sbsigntools)은 DelayOS/Arch 저장소에서 옵니다.
   - `systemd-boot-cachyos-signed` 패키지는 설치하지 않고, 서명을 확인한 패키지에서 **서명된 EFI 파일만 그대로** 꺼내 씁니다. 이 패키지는 정확히 한 버전의 systemd(`systemd=262.2-1`)를 요구해서, 설치하면 Arch가 새 systemd를 낼 때마다 시스템 업데이트가 멈추기 때문입니다.
2. 도구 `sbctl`, `sbsigntools`, `tpm2-tools`, `efibootmgr`를 DelayOS/Arch 저장소에서 설치합니다.
3. CachyOS 서명 systemd-boot를 EFI 파티션의 `EFI/cachyos-eac/`에, 커널과 initramfs를 `/<machine-id>/linux-cachyos-eac/`에 두고, 부팅 항목 `loader/entries/cachyos-eac.conf`와 펌웨어 항목 "CachyOS EAC"(`efibootmgr --create-only`)를 만듭니다.
4. **CachyOS EAC CA를 Secure Boot db에 등록합니다 (sbctl).**
   - 이미 sbctl로 만든 내 키를 쓰고 있으면: `sbctl enroll-keys --append --partial db --custom --ignore-immutable` (한 번만).
   - 처음이면 펌웨어가 **설정 모드(Setup Mode)**여야 합니다. 설정 모드가 아니면 아래 안내가 나오고 여기서 멈춥니다. 설정 모드로 바꾼 뒤 `delay-eac setup --cachyos`를 다시 실행하면 `sbctl create-keys` → `sbctl enroll-keys --microsoft --firmware-builtin --custom`(ASUS·Gigabyte 보드는 `--firmware-builtin` 없이)으로 **내 키 + Microsoft 키 + CachyOS EAC CA**를 등록합니다. Microsoft 키는 항상 함께 등록되므로 Windows와 그래픽카드 펌웨어(옵션 ROM)는 계속 부팅됩니다. 등록 뒤 db에 Microsoft 인증서가 없으면 Secure Boot를 켜지 말라고 경고하고 멈춥니다.

### BIOS에서 할 일 (CachyOS 방식)

**A. 설정 모드로 바꾸기 (처음 한 번, 키 등록 전)**

1. 설정 앱의 **BIOS 설정 열기** 또는 `systemctl reboot --firmware-setup`.
2. Secure Boot는 **끈(Disabled)** 상태로 둡니다.
3. 키 관리에서 Secure Boot 키를 지웁니다. 제조사마다 이름이 다릅니다.
   - ASUS: Secure Boot → Key Management → **Clear Secure Boot Keys**
   - MSI: Secure Boot Mode **Custom** → Key Management → **Delete All Secure Boot Variables**
   - Gigabyte: Secure Boot Mode **Custom** → **Delete All Secure Boot Variables**
   - Lenovo: Security → Secure Boot → **Reset to Setup Mode** (또는 Clear All Secure Boot Keys)
   - Dell: Secure Boot → Expert Key Management → Enable Custom Mode → **Delete All Keys**
   - HP: Secure Boot Configuration → **Clear Secure Boot Keys**
   - **"Restore Factory Keys / Install Default Keys"는 고르지 마세요**(설정 모드가 풀립니다).
4. 저장하고 DelayOS로 부팅한 뒤 설정 앱의 **키 등록**(또는 `delay-eac setup --cachyos`).

설정 모드에서는 Secure Boot 검사가 없으므로 그동안 Windows와 DelayOS 모두 그대로 부팅됩니다. **BitLocker**를 쓰는 Windows는 다음 부팅 때 복구 키를 물을 수 있고, TPM에 묶인 LUKS 디스크는 암호를 묻습니다. 미리 확인해 두세요.

**B. 키 등록 뒤**

- **Secure Boot 켜기.** 이때 키를 지우거나 "Restore Factory Keys"를 고르지 마세요(CachyOS EAC CA가 지워집니다).
- **TPM 2.0 켜기** (Intel PTT / AMD fTPM), **IOMMU 켜기** (Intel VT-d / AMD-Vi).
- MSI: "Secure Boot Preset"을 **Maximum Security**로(오래된 펌웨어는 "Image Execution Policy"를 모든 장치에 **Deny Execute**로).

### 쓰는 법

- EAC 게임을 할 때: 설정 앱의 **CachyOS EAC로 다시 시작**, 또는 `delay-eac boot --cachyos`. 다음 한 번만 CachyOS EAC 커널로 시작합니다.
- 확인: CachyOS EAC 커널에서 `delay-eac status` (8가지 조건). 다른 방식은 `delay-eac status --mode delayos`.
- 게임이 끝나면 다시 시작하면 일반 DelayOS로 돌아옵니다.
- 커널 업데이트: `sudo delay-eac update --cachyos`. `pacman -Syu`는 CachyOS 패키지를 업데이트하지 않습니다(CachyOS 저장소를 pacman.conf에 넣지 않았기 때문). 예외: CPU 최적화를 CachyOS 저장소로 켠 경우(`delay-cpu-opt enable --source cachyos`)에는 `pacman -Syu`가 함께 업데이트합니다.
- initramfs가 다시 만들어지거나 마이크로코드가 바뀌면 pacman 훅(`96-delay-eac-cachyos.hook`)이 EFI 파티션의 파일과 부팅 항목을 확인합니다.

### 이 방식의 대가

- 안티치트 모드에서는 DelayOS 커널이 아니라 **CachyOS의 커널**이 돌아갑니다. DelayOS 커널 설정(스케줄러 튜닝 등)과 다를 수 있습니다. 일반 모드는 그대로 `linux-delayos`입니다.
- **Secure Boot와 일반 DelayOS:** 새 키를 등록하면 펌웨어는 Microsoft·내 키·CachyOS EAC CA로 서명된 것만 시작합니다. 이 PC가 DelayOS Secure Boot 경로(shim, [secure-boot.md](secure-boot.md))로 설치되었으면 일반 DelayOS도 Secure Boot를 켠 채 부팅됩니다. 아니면(서명 없는 GRUB) 일반 DelayOS는 **Secure Boot를 끈 상태에서만** 부팅되므로, EAC 게임을 할 때만 Secure Boot를 켜거나 `sudo delay-winsetup sb-setup`으로 DelayOS Secure Boot 경로를 먼저 설정하세요. `delay-eac status`가 어느 쪽인지 알려 줍니다. DelayOS는 자기 GRUB이나 커널을 내 sbctl 키로 서명하지 않습니다.
- 일반 커널용 모듈(xpadneo, v4l2loopback)과 서명 없는 DKMS 모듈(VirtualBox 등), 최대 절전, `/dev/mem`·MSR 쓰기 도구는 안티치트 모드에서 동작하지 않습니다.
- **NVIDIA:** CachyOS의 NVIDIA 모듈은 정확히 같은 버전의 드라이버(`nvidia-utils` / `nvidia-580xx-utils`)를 요구합니다. DelayOS는 드라이버를 CachyOS 것으로 바꾸지 않으므로, 버전이 다르면 설정이 아무것도 바꾸지 않고 멈춥니다(지금: Arch 620.73.04, CachyOS 모듈 620.85.02). 버전이 같아질 때까지 기다리거나 CPU 최적화를 CachyOS 저장소로 켜세요(드라이버도 CachyOS 빌드가 됩니다). 설치한 뒤 Arch의 `nvidia-utils`만 먼저 새 버전으로 올라가면 `pacman -Syu`가 "linux-cachyos-eac-nvidia-open이 필요로 함" 오류로 멈출 수 있습니다. 그때는 `sudo delay-eac update --cachyos`(CachyOS가 같은 버전을 냈으면) 또는 `sudo pacman -R linux-cachyos-eac-nvidia-open` 후 업데이트하세요.
- GRUB 메뉴에 "CachyOS EAC (EFI BootNext)"가 보이면 골라도 됩니다. 단 `GRUB_SAVEDEFAULT=true`이면 그 항목을 기억해 매번 EAC로 시작하므로 고르지 마세요.
- `/boot`가 암호화된 디스크에 있으면 쓸 수 없습니다(initramfs를 암호화되지 않은 EFI 파티션에 두기 때문). EFI 파티션에 약 100MB의 여유 공간이 필요합니다.
- systemd-boot로 부팅하는 PC는 이 방식을 지원하지 않습니다(DelayOS 기본 설치는 GRUB).

### 되돌리기 (CachyOS 방식)

```bash
sudo delay-eac remove --cachyos
```

펌웨어 항목 "CachyOS EAC", `linux-cachyos-eac`와 모듈 패키지, `cachyos-eac-signing-key`, EFI 파티션의 `EFI/cachyos-eac`·`/<machine-id>/linux-cachyos-eac`·`loader/entries/cachyos-eac.conf`를 지웁니다. 일반 DelayOS와 GRUB은 그대로입니다.

CachyOS EAC CA와 sbctl로 등록한 내 키는 펌웨어에 남습니다(아무것도 시작하지 않으면 영향이 없습니다). 펌웨어도 원래대로 돌리려면 BIOS에서 **Restore Factory Keys(공장 키 복원)**를 고르세요. 공장 키에는 Microsoft 키가 들어 있어 Windows와 DelayOS Secure Boot 경로(shim)는 계속 부팅됩니다.
