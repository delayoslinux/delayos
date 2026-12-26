# Secure Boot를 켠 채로 DelayOS 쓰기

DelayOS 설치 USB는 UEFI Secure Boot를 지원합니다. PC가 아직 DelayOS 인증서를 신뢰하지 않으면 첫 부팅 때 인증서 등록을 요청할 수 있습니다. 기존 등록이 유지되는 동안에는 같은 인증서로 서명된 부팅 파일을 사용할 때 다시 등록할 필요가 없습니다.

## 부팅 전에 확인할 사항

먼저 [한국어판 또는 글로벌판 ISO와 SHA-256 파일](../../README.ko.md)을 받아 해시를 비교하세요. 설치 USB에 포함된 공개 인증서는 두 판 모두 같습니다.

| 2026년 12월 24일 베타 | 확인할 값 |
|---|---|
| 파일 | `delayos-general-ca.cer` |
| 인증서 이름 | `DelayOS General Boot CA 2026` |
| 인증서 SHA-256 | `18f6776889fa13ca8694c63d93e58d66594b4d221f80e70894b730bde934808b` |

인증서 파일을 읽을 수 있는 환경에서는 파일이 들어 있는 폴더에서 `sha256sum delayos-general-ca.cer` 또는 PowerShell의 `Get-FileHash .\delayos-general-ca.cer -Algorithm SHA256`을 실행합니다. 위 지문은 인증서 파일에만 해당합니다. ISO나 인증서의 해시가 다르거나 출처를 확인할 수 없으면 등록을 중단하세요.

파란 화면은 설치 프로그램보다 먼저 실행되는 `MokManager`의 키 관리 메뉴입니다. `Select Key`에 보이는 `ARCHISO_EFI`는 설치 USB의 파티션 이름입니다. 이 항목을 선택한 다음 인증서 파일을 고릅니다.

## USB 만들기

아래 표는 USB를 만드는 방식에 따라 파일이 배치되는 위치를 설명합니다. 기종과 펌웨어에 따라 부팅 메뉴가 다릅니다.

| 도구 | 설정 | 만들어지는 USB |
|---|---|---|
| **Rufus** | "ISO 이미지 모드로 쓰기(권장)" | FAT32 파티션 하나에 ISO의 파일을 복사. 파티션 방식은 GPT·MBR 모두 됩니다 |
| **Rufus** | "DD 이미지 모드로 쓰기" | ISO를 그대로 기록 |
| balenaEtcher, `dd`, GNOME 디스크 등 | (설정 없음) | ISO를 그대로 기록 |
| Ventoy | ISO 파일을 Ventoy USB에 복사 | 아래 "자주 묻는 것"의 Ventoy 항목 참고 |

Rufus가 ISO 모드와 DD 모드 중 무엇으로 쓸지 물으면 **어느 쪽을 골라도 됩니다.**

> 이전 ISO(라이브 이미지 파일 `airootfs.sfs`가 5.5GB)는 Rufus의 **ISO 모드로 만든 USB가 실제 PC에서 부팅되지 않았습니다.**
> FAT32는 파일 하나에 4GB까지만 담으므로 Rufus가 대신 NTFS 파티션과 `UEFI:NTFS`라는 작은 연결 부트로더로 USB를 만드는데,
> 펌웨어의 부팅 메뉴에 그 USB가 "Partition 1", "Partition 2" 두 개로 나오고 둘 다 시작되지 않았습니다.
> 지금 ISO는 **모든 파일이 4GB 미만**이라 Rufus가 평범한 FAT32 USB(파티션 하나)를 만들고, 펌웨어가 `\EFI\BOOT\BOOTx64.EFI`(shim)를 바로 실행합니다.
> Rufus 화면의 "파일 시스템"이 **FAT32**로 표시되는지 확인하세요(NTFS로 바꾸지 마세요).

## 처음 부팅할 때: DelayOS 키 등록 (PC마다 한 번)

다음 단계는 검증한 DelayOS USB에서 처음 키를 등록할 때만 진행합니다. 방향키로 항목을 고르고 Enter로 선택합니다. 제조사 경고만 보이거나 화면이 다르면 아래 문제 해결 표를 확인하세요.

**1. `Verification failed: (0x1A) Security Violation` 이 나오면 Enter (`OK`)**

![1단계: Verification failed 화면](../assets/secure-boot/01-verification-failed.png)

**2. `Shim UEFI key management` 화면에서 아무 키나 누릅니다** (10초 안에. 놓치면 PC가 다시 시작되고 1번부터 다시 나옵니다.)

![2단계: Shim UEFI key management, Press any key](../assets/secure-boot/02-press-any-key.png)

**3. `Enroll key from disk` 를 고르고 Enter**

![3단계: Perform MOK management 메뉴](../assets/secure-boot/03-enroll-key-from-disk.png)

**4. 목록에서 DelayOS USB(`ARCHISO_EFI`)를 고르고, `delayos-general-ca.cer` 파일을 고릅니다**

![4단계: 볼륨 선택](../assets/secure-boot/04-select-volume.png)

![4단계: delayos-general-ca.cer 선택](../assets/secure-boot/05-select-cer.png)

**5. `Continue` → `Yes` → `Reboot`**

![5단계: Enroll MOK, Continue](../assets/secure-boot/06-continue.png)

![5단계: Enroll the key(s)? Yes](../assets/secure-boot/07-yes.png)

![5단계: Reboot](../assets/secure-boot/08-reboot.png)

PC가 다시 시작되고, 이번에는 DelayOS가 부팅됩니다. 암호는 묻지 않습니다.

요약하면: **Enter → 아무 키 → `Enroll key from disk` → USB의 `delayos-general-ca.cer` → `Continue` → `Yes` → `Reboot`.**

### 그다음에는

- 설치 USB와 설치된 DelayOS는 같은 인증서를 사용합니다. PC의 등록 정보가 유지되면 설치 후 다시 등록할 필요가 없습니다.

- 확인: 터미널에서 `mokutil --sb-state` → `SecureBoot enabled`.
- 등록을 지우려면: `sudo mokutil --delete /usr/share/delayos/secureboot/general/delayos-general-ca.cer` 후 다시 시작(파란 화면에서 확인).
  지운 뒤에는 Secure Boot를 켠 채로 DelayOS가 부팅되지 않습니다.

### 자주 묻는 것

| 상황 | 해결 |
|---|---|
| 파란 화면 없이 "Secure Boot Violation", "Invalid signature" 같은 제조사 메시지만 나오고 멈춤 | 그 PC의 펌웨어가 Microsoft의 "3rd Party UEFI CA"를 믿지 않도록 설정되어 있습니다(일부 노트북의 기본값: Lenovo "Allow Microsoft 3rd Party UEFI CA", Dell/HP/Surface의 비슷한 항목). BIOS에서 그 항목을 켜세요. Secure Boot 자체는 켠 채로 둡니다. |
| 4번에서 USB가 목록에 여러 개 보임 | `ARCHISO_EFI`라고 적힌 것(또는 USB 장치 경로)을 고릅니다. 맨 위 폴더에 `delayos-general-ca.cer`가 보이면 맞습니다. Rufus의 "ISO 모드"나 파일 복사로 만든 USB는 USB 이름(`DELAYOS_…`) 아래 맨 위 폴더에 있습니다. |
| 실수로 `Continue boot`를 눌렀음 | 등록되지 않은 채로 다시 "Verification failed"가 나옵니다. 1번부터 다시 하면 됩니다. |
| 등록했는데도 "Verification failed"가 계속 나옴 | BIOS 업데이트나 "키 초기화(Restore factory keys)"를 하면 등록이 지워질 수 있습니다. 다시 등록하세요. 그래도 안 되면 아래 "SBAT" 항목을 보세요. |
| Ventoy로 만든 USB | 부팅됩니다(Ventoy 1.1.18로 가상 머신에서 확인: BIOS, UEFI, UEFI + Secure Boot). Secure Boot를 켠 PC에서는 Ventoy 자체의 키 등록(Ventoy 문서의 "Enroll Key": `ENROLL_THIS_KEY_IN_MOKMANAGER.cer`)을 먼저 하고, 그 뒤 DelayOS는 Ventoy의 방식으로 시작됩니다. 이 경로에서는 DelayOS 키 등록 화면이 나오지 않으므로, Secure Boot를 켠 채로 **설치까지** 할 때는 Rufus(ISO 모드·DD 모드)·balenaEtcher·`dd`로 만든 USB를 권장합니다(Ventoy로 설치하면 설치된 DelayOS의 첫 부팅 때 `Enroll MOK` → `Continue` → `Yes` → 암호 `delayos` 화면이 나옵니다. 이 조합은 확인하지 못했습니다). |
| Rufus가 "NTFS"로 만들었거나 USB가 "Partition 1 / Partition 2"로 보이고 `grub>` 프롬프트에서 멈춤 | 4GB가 넘는 파일이 든 ISO(이전 DelayOS ISO, 또는 4GB 이상의 Windows ISO를 넣은 개인용 ISO)를 ISO 모드로 쓴 경우입니다. Rufus가 NTFS + `UEFI:NTFS`로 만들고, 그 경로에서는 서명된 GRUB이 자기 설정 파일을 찾지 못합니다. 새 ISO로 다시 만들거나 DD 모드로 쓰세요. |
| EAC Linux v2(안티치트 모드)를 쓰려는 경우 | Epic의 규칙상 일반 키가 등록되어 있으면 조건을 채울 수 없습니다. 일반 키는 안티치트 키와 다른 CA이고, Epic은 등록된 MOK가 모두 잘 알려진 키이기를 요구합니다(`delay-eac status`에 알 수 없는 MOK로 표시). `sudo mokutil --delete /usr/share/delayos/secureboot/general/delayos-general-ca.cer`로 일반 CA를 빼고 안티치트 항목(`linux-delayos-eac`)으로만 부팅하세요(docs/ko/eac-linux-v2.md). |

## 어떻게 동작하나

DelayOS는 Microsoft가 직접 서명해 준 부트로더가 없으므로, 대부분의 배포판처럼 **shim + MOK** 방식을 씁니다.

```
펌웨어 (Microsoft UEFI CA를 신뢰)
  └─ \EFI\BOOT\BOOTx64.EFI   shim (Microsoft 서명, shim-signed 패키지의 Fedora shim)
       ├─ \EFI\BOOT\mmx64.efi   MokManager (키 등록 화면)
       └─ \EFI\BOOT\grubx64.efi  GRUB (DelayOS 일반 키로 서명, SBAT 포함, 모듈 내장, TPM 측정)
            └─ /arch/boot/x86_64/vmlinuz-linux-delayos   커널 (DelayOS 일반 키로 서명. GRUB이 shim을 통해 검증)
                 └─ initramfs → 라이브 시스템 (initramfs와 squashfs는 서명 검증 대상이 아님: GRUB+shim의 일반적인 범위)
```

- shim은 GRUB을, GRUB은 커널을 **이 PC에 등록된 키(MOK)** 로 검증합니다. 위에서 등록한 `delayos-general-ca.cer`가 그 키(공개 인증서)입니다.
- 설치 USB와 설치된 시스템은 **같은 서명 파일**(`delayos-sb-general` 패키지의 `grubx64.efi`와 서명된 커널)을 씁니다. 그래서 등록은 PC마다 한 번입니다.
- USB에는 공개 인증서만 들어 있습니다. 서명에 쓰는 개인 키는 빌드 서버에만 있고 저장소·ISO·패키지 어디에도 들어가지 않습니다.
- Secure Boot가 꺼진 UEFI에서는 같은 경로(shim → GRUB → 커널)가 검증 없이 그대로 부팅됩니다. BIOS(레거시)에서는 예전처럼 syslinux로 부팅합니다.
- 12월 24일판 UEFI USB의 GRUB은 1초 동안 메뉴를 숨깁니다. 이때 **F4** 또는 **Esc**를 누르면 안전 그래픽 모드와 다른 언어를 선택할 수 있습니다. 펌웨어가 키 상태를 전달하면 Shift를 누른 채 부팅해도 됩니다.
- GRUB은 Secure Boot가 켜져 있으면(shim lock) 디스크의 글꼴 파일을 열지 않습니다(`prohibited by secure boot policy`). 그래서 한글 글꼴(GNU Unifont)과 작은 `grub.cfg`가 서명된 GRUB 이미지 안(memdisk)에 들어 있습니다. memdisk가 있는 이미지는 `prefix`가 `(memdisk)/boot/grub`로 시작하므로, 그 안의 `grub.cfg`가 부팅한 파티션의 `EFI/DelayOS/grub.cfg`로 넘겨 줍니다. 글꼴이 없던 2026.11.26 빌드에서는 Secure Boot를 켠 PC의 부팅 메뉴가 영어와 `?` 테두리로 나왔고, 설치 USB를 시작할 때 위 오류가 잠깐 보였습니다.

### 설치된 시스템

Secure Boot가 켜진 채로 설치하면 설치 프로그램(Calamares의 `delayos_winsetup` 단계 → `delay-winsetup sb-install`)이 부트로더 설치 직후에
`EFI/DelayOS/`와 `EFI/BOOT/`에 shim, MokManager, 서명된 GRUB, 인증서를 놓고, `/boot/vmlinuz-linux-delayos`를 서명된 이미지로 두고,
펌웨어 부팅 항목 "DelayOS"가 shim을 가리키게 합니다. 이 PC에 키가 이미 등록되어 있으면(`mokutil --test-key`) 등록 요청을 다시 넣지 않습니다.

- 커널이 업데이트되면 pacman 훅(`95-delay-sb-kernel.hook`)이 서명된 이미지를 다시 `/boot`에 놓습니다.
- 서명된 것은 `linux-delayos`뿐입니다. 예비 커널 `linux-lts`와 직접 설치한 커널은 Secure Boot를 켠 상태에서는 부팅되지 않으므로,
  Secure Boot가 켜져 있으면 부팅 메뉴("DelayOS 고급 옵션"과 "이전 상태로 부팅")에 나오지 않습니다. GRUB이 부팅할 때 판단하므로(`shim_lock`)
  Secure Boot를 끄면 다시 나옵니다. Secure Boot를 켠 채로 쓸 예비 부팅은 "이전 상태로 부팅"의 `linux-delayos` 항목입니다.
- Secure Boot를 **끈 채로** 설치한 PC는 예전처럼 서명 없는 GRUB으로 설치됩니다. 나중에 켜고 싶으면 `sudo delay-winsetup sb-setup`을 한 번 실행하세요
  (키가 등록되어 있지 않으면 다음 시작 때 파란 화면에서 `Enroll MOK` → `Continue` → `Yes` → 암호 `delayos` → `Reboot`).

## 빌드하는 사람을 위해

1. 일반 서명 키(한 번만): `sudo tools/make-delayos-general-key.sh` → `/root/delayos-keys/delayos-general-*`. CA 개인 키는 오프라인으로 옮깁니다. **키를 바꾸면 모든 사용자가 다시 등록해야 합니다.**
2. `sudo ./build.sh`. 키가 있으면:
   - `delayos-sb-general` 패키지를 만듭니다(서명된 GRUB과 커널, 공개 인증서). 개인 키는 이때만, 빌드 사용자의 임시 폴더에 복사되었다가 지워집니다.
   - `mkarchiso`가 만든 ISO를 `tools/iso-secureboot.sh`가 다시 씁니다: EFI 파티션 이미지를 shim + MokManager + 서명된 GRUB + `grub.cfg` + 인증서로 새로 만들고,
     ISO의 커널을 서명된 이미지로 바꾸고, `/delayos-general-ca.cer`를 넣습니다. BIOS 부팅(syslinux)과 볼륨 UUID·레이블은 그대로입니다. 이 단계에는 개인 키가 필요 없습니다.
     Ventoy처럼 ISO 파일을 자기 GRUB으로 시작하는 도구를 위해 평범한 `/boot/grub/grub.cfg`(커널과 initramfs 한 항목)도 넣습니다. mkarchiso의 systemd-boot 항목(`/loader`)을 지우기 때문에,
     이 파일이 없으면 Ventoy가 고쳐 넣을 initramfs를 찾지 못합니다. DelayOS의 서명된 GRUB은 이 파일을 읽지 않습니다(`/EFI/DelayOS/grub.cfg`만 읽음).
   - 게시된 `[delayos]` 저장소에 지금 커널로 만든 `delayos-sb-general`이 있으면 (서명은 이미 되어 있으므로) 그 패키지를 받아 같은 일을 합니다([packaging.md](packaging.md)의 "새 빌드 장비에서 ISO 다시 만들기").
   - **키가 없으면 빌드가 맨 처음에 멈춥니다**(배포용 ISO는 언제나 서명합니다). 시험용으로만 `sudo ./build.sh --unsigned`(또는 `DELAYOS_UNSIGNED=1`): 파일 이름과 볼륨 레이블에 `UNSIGNED`가 붙고(`delayos-…-UNSIGNED-x86_64.iso`, `DELAYOS_YYYYMM_UNSIGNED`) Secure Boot를 꺼야 부팅합니다. 게시하지 않습니다.
     키가 있는데도 서명되지 않은 경우(`shim-signed`(AUR)가 빌드되지 않은 경우 등)에는 ISO 이름을 `…-UNSIGNED-x86_64.iso`로 바꾸고 빌드를 실패로 끝냅니다.
     빌드 VM(`tools/vm/build-vm.ps1 build`)도 시작 전에 `/root/delayos-keys`의 세 파일을 확인합니다(이 VM의 `/root`는 RAM이라 전원을 끄면 키가 사라집니다: 끄지 말고 일시 중지).
3. 이미 만든 ISO에 나중에 적용할 수도 있습니다(그 ISO의 커널로 만든 `delayos-sb-general` 패키지가 있을 때):
   ```bash
   sudo tools/iso-secureboot.sh --iso delayos-YYYY.MM.DD-x86_64.iso --out delayos-sb.iso \
        --sb-pkg delayos-sb-general-*.pkg.tar.zst --shim-pkg shim-signed-bin-*.pkg.tar.zst \
        --opts "$(grep -o "^LIVE_OPTS='.*'" build.sh | cut -d"'" -f2)"
   ```
4. 확인: `sbverify --list` / `sbverify --cert delayos-general-ca.crt`로 `grubx64.efi`와 커널을, 가상 머신(Secure Boot 켬)에서 실제 부팅을 확인합니다.
   `delayos-sb-general`을 다시 만든 뒤에는 가상 머신(Secure Boot 켬)에서 (1) 키를 누르지 않았을 때 바로 부팅되는지(`grub>` 프롬프트에서 멈추면 memdisk의 `grub.cfg`가 빠진 것입니다), (2) Esc로 연 부팅 메뉴가 한글인지 꼭 확인합니다.

### 파일 하나는 4GiB 미만 (Rufus ISO 모드, FAT32)

Rufus의 "ISO 모드"처럼 ISO의 파일을 USB에 **복사**하는 도구는 FAT32 파티션을 만듭니다. FAT32는 파일 하나에 4GiB − 1바이트까지만 담습니다.
그보다 큰 파일이 있으면 Rufus는 NTFS 파티션 + `UEFI:NTFS` 연결 부트로더로 바꾸는데, 그 USB는 많은 PC에서(특히 Secure Boot를 켠 상태에서) 시작되지 않습니다.
그래서 ISO의 모든 파일을 4GiB 미만으로 유지합니다.

- **라이브 이미지(`arch/x86_64/airootfs.sfs`)에서 뺀 것은 USB의 `/delayos` 폴더에 따로 실립니다.**
  - `/delayos/pkgs/`: 설치된 시스템에는 들어가지만 라이브 세션에는 필요 없는 패키지(예: Wine, 딜레이엔진의 Proton, 프린터·스캐너 같은 하드웨어 도우미, 호환 글꼴)와
    그 의존성. 작은 pacman 저장소 형태(`*.pkg.tar.zst`, `delayos-medium.db`, `install.list`)이고 목록은 `profile/packages-medium.x86_64`입니다.
    설치 프로그램이 이미지 복사 직후 여기서 설치합니다(`delay-postinstall` → `/usr/lib/delayos/delay-medium install`). **인터넷이 필요 없고**, 버전은 이미지와 같은 시점의 것입니다.
    설치 프로그램에서 "최소 설치"를 고르면 `optional`로 표시한 패키지를 건너뜁니다. USB를 읽지 못해 설치하지 못한 패키지는 인터넷에 연결된 첫 부팅 때
    `delay-medium-apps.service`가 받아서 설치하고 알림을 띄웁니다.
  - `/delayos/recovery/`: 복구 환경 "DelayOS 복구"(약 400MB, 압축되지 않음). 라이브 시스템에서는 `/usr/share/delayos/recovery/image`가 이 폴더를 가리키는 링크이고,
    설치 프로그램이 설치된 시스템에는 파일 자체를 복사해 넣습니다.
- 이미지 압축은 zstd 19단계(1MiB 블록)입니다. 푸는 속도는 9단계와 같고 약 8% 작습니다.
- `build.sh`는 마지막에 `tools/iso-medium.sh --check`로 ISO의 모든 파일 크기를 확인합니다. 4GiB 이상인 파일이 있으면 **빌드가 실패**하고, `airootfs.sfs`가 3.9GiB를 넘으면 경고합니다.
  그때는 패키지를 `profile/packages-medium.x86_64`로 더 옮기세요(라이브 세션과 설치 프로그램이 쓰는 것, 라이브 사용자가 속하는 그룹을 만드는 `docker`, 커널과 드라이버는 옮기지 않습니다).
- 라이브 부팅 옵션은 `copytoram=n`입니다. archiso는 이미지가 4GiB 미만이고 메모리가 넉넉하면 이미지를 통째로 RAM에 복사한 뒤 USB를 분리하는데(`copytoram=auto`),
  그러면 부팅이 몇 분 늦어지고 설치 프로그램이 USB의 이미지·커널·`/delayos`를 읽지 못합니다.
- 파일 복사로 만든 USB에서 미디어를 찾는 방법: GRUB은 표식 파일 `/boot/<ISO UUID>.uuid`가 있는 볼륨을 찾고(`search --file`), 그 볼륨의 파일 시스템 UUID(FAT32는 볼륨 일련번호)를
  `archisosearchuuid=`로, 표식 파일을 `archisosearchfilename=`으로 커널에 넘깁니다. archiso는 UUID로 못 찾으면 모든 파티션에서 표식 파일을 찾습니다. BIOS(syslinux) 부팅도 같은 방식으로 찾습니다.
  ISO 9660 레이블이나 UUID에 기대지 않으므로 Rufus가 레이블을 11자로 자르거나 대문자로 바꾸어도 상관없습니다.

### SBAT (부트로더 폐기 목록)

shim은 GRUB에 들어 있는 SBAT 세대 번호가 PC에 저장된 폐기 수준(SbatLevel)보다 낮으면 실행을 거부합니다.

- Arch의 `/usr/share/grub/sbat.csv`는 `grub,4`라고 적혀 있지만, shim 16의 최신 수준(2025051000)은 `grub,5` 미만을 폐기합니다.
  `delayos-sb-general`은 GRUB이 스스로 알고 있는 세대(빌드 시점의 "Global SBAT level")를 적습니다. 빌드 로그의 `SBAT: this GRUB is generation N` 줄을 확인하세요.
- shim이나 GRUB을 올릴 때마다 가상 머신에서 `sudo mokutil --set-sbat-policy latest` 후 두 번 다시 시작해서(`mokutil --list-sbat-revocations`로 확인) 부팅되는지 봅니다.
- shim 자체가 폐기되면(새 SBAT 수준이 `shim,5` 이상을 요구) 새 `shim-signed`로 ISO를 다시 만들어야 합니다. 설치된 시스템은 `sudo delay-winsetup sb-setup`이 새 shim을 다시 놓습니다.

### 알려진 한계

- 12월 24일 두 ISO의 `BOOTx64.EFI`에는 Microsoft UEFI 2011 및 2023 계열 서명이 모두 있습니다. `mmx64.efi`는 Fedora가 서명한 MokManager입니다. 부팅 가능 여부는 해당 PC의 신뢰 목록과 폐기 목록에도 영향을 받습니다.
- "Microsoft 3rd Party UEFI CA"를 기본으로 꺼 둔 PC(Secured-core 노트북 등)는 BIOS에서 그 항목을 켜야 합니다. Secure Boot를 끄는 것은 아닙니다.
- 이 문서에서 확인한 대상은 x86-64 UEFI입니다. 32비트 UEFI의 Secure Boot는 검증하지 않았습니다.
- initramfs와 커널 명령줄은 검증되지 않습니다(통합 커널 이미지 UKI가 아님). 일반 `linux-delayos`는 커널 잠금(lockdown)을 강제하지 않습니다. 이 구성의 목적은 "Secure Boot를 끄지 않아도 된다"이지 변조 방지 체인이 아닙니다.
