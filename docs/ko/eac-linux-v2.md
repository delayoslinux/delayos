# 안티치트 모드 (Easy Anti-Cheat Linux v2)

Epic은 2026년 10월 14일에 Easy Anti-Cheat(EAC) Linux v2를 발표했습니다. EAC v2 게임은 PC가 아래 8가지 조건을 모두 갖춰야 실행됩니다. 조건이 맞지 않으면 게임이 오류 메시지를 띄우고 끝납니다. 계정이 정지되지는 않습니다.

DelayOS는 이 조건을 갖춘 별도 부팅 항목 **"DelayOS (안티치트 모드)"**를 제공합니다. 평소에는 지금처럼 일반 모드(`linux-delayos`)로 쓰고, EAC 게임을 할 때만 안티치트 모드로 부팅하면 됩니다.

> **아직 남은 한 가지 (DelayOS가 해결할 일):** EAC는 Epic이 승인한 "잘 알려진 키"로 서명된 커널만 받아들입니다. 지금 승인된 키는 Canonical(Ubuntu), Fedora, Universal Blue, Debian, openSUSE, SUSE, Rocky Linux, AlmaLinux, Microsoft UEFI CA입니다. DelayOS 키는 Epic에 승인을 요청한 상태입니다(linux-gaming@epicgames.com). **승인 전까지는 아래 설정을 모두 마쳐도 EAC 게임이 실행을 거부합니다.** 설정 앱의 "앱 지원 → 안티치트 (EAC Linux v2)" 카드에 승인 상태가 표시됩니다. 그동안은 일반 모드(`linux-delayos`)로 다른 게임을 그대로 즐기세요.


## DelayOS 커널만 있는 이유

15~17라운드에는 CachyOS가 자기 키로 서명한 EAC 커널로 부팅하는 두 번째 방식도 있었습니다. 18라운드부터 DelayOS는 직접 만들고 서명한 커널(`linux-delayos-eac`)만 제공합니다. 다른 배포판의 커널로 부팅하면 안티치트 모드에서는 DelayOS 커널 설정이 적용되지 않고, DelayOS가 만들지 않은 것은 DelayOS가 고치거나 업데이트할 수도 없습니다. Epic이 DelayOS 키를 검토하는 동안에도, 여러분이 실행하는 것은 모두 DelayOS가 만들고 서명한 것으로 두려고 합니다.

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

## 예전 CachyOS 방식 지우기 (15~17라운드에 설정한 경우)

예전에 CachyOS 서명 커널 방식을 설정했다면 설정 앱의 안티치트 카드에 **제거** 버튼이 나오고, `delay-eac status`에도 안내가 한 줄 나옵니다. 직접 지우려면:

```bash
sudo delay-eac remove --cachyos
```

펌웨어 항목 "CachyOS EAC", `linux-cachyos-eac`와 모듈 패키지, `cachyos-eac-signing-key`, EFI 파티션의 `EFI/cachyos-eac`·`/<machine-id>/linux-cachyos-eac`·`loader/entries/cachyos-eac.conf`를 지웁니다. 일반 DelayOS와 GRUB은 그대로입니다.

CachyOS EAC CA와 sbctl로 등록한 내 키는 펌웨어에 남습니다(그것만으로는 아무것도 시작하지 않습니다). 펌웨어도 원래대로 돌리려면 BIOS에서 **Restore Factory Keys(공장 키 복원)**를 고르세요. 공장 키에는 Microsoft 키가 들어 있어 Windows와 DelayOS Secure Boot 경로(shim)는 계속 부팅됩니다.
