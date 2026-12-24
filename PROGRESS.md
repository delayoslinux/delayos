# DelayOS development

## 2026-12-24 · Linux 7.4 and offline recovery

[Download the signed 2026.12.17 beta](https://github.com/delayoslinux/delayos/releases/tag/v2026.12.17-beta) for Linux 7.3.9. The following work is in the source tree. There is no 7.4 release ISO yet.

| Area | Checked locally | Still to verify |
|---|---|---|
| Kernel | Built the general and EAC kernels with 7.4 patches, including BORE and BBRv3. Built NVIDIA 580 and open modules, xpadneo and v4l2loopback. | Signed boots on physical machines, GPU drivers and anti-cheat support |
| Desktop | Tested shell configuration, event handling, low-memory policy and native builds. | Input latency, display scaling and task switching on physical hardware |
| Windows apps | Tested the launcher with disposable KVM guests, including forced exits and managed saves. | Windows RemoteApp, Photoshop, pen input and GPU acceleration |
| Recovery | Tested the recovery environment in virtual disks with BIOS and UEFI layouts. | End-to-end install and restore from the final signed image |
| Media | Checked VM runtime files, offline package contents, recovery kernel reference and the size boundary in tests. | One signed ISO at or below 2,000,000,000 bytes with all components present |

### Media tests

The [package build](https://github.com/delayoslinux/delayos/actions/runs/51499646741) and [Windows build](https://github.com/delayoslinux/delayos/actions/runs/51499646796) passed on the 7.4 integration commit. The Windows tests also read both signed December images locally and passed 136 checks per image, including Rock Ridge names, package lists, file extents and GRUB entries.

With the 7.4 kernel and a read-only virtual disk, the initramfs mounted the live system and found the launcher, QEMU, FreeRDP, libvirt, recovery image and offline database. Tests covered QEMU's PC model with qemu64 and 1 GiB, Q35 with Nehalem and 2 GiB, and Q35 with KVM. Physical boards and a full installation from signed 7.4 media remain untested.

| Live initramfs | Bytes | Median guest time | Available memory |
|---|---:|---:|---:|
| XZ | 55,768,212 | 1.885 s | 711,300 KiB |
| XZ with x86 BCJ | 55,635,324 | 1.888 s | 711,696 KiB |
| BCJ with modules and firmware expanded before packing | 48,441,596 | 2.689 s | 634,272 KiB |

Each row covers five runs on the same 1 GiB KVM guest. The timer ended at shutdown after an initramfs mount check, including a fixed 0.5 s console wait. It does not measure time to the desktop. The selected BCJ filter saved 132,888 bytes. The two images had identical early archives and the same files, apart from the compression options recorded in `buildconfig`. The smaller third image cost about 75 MiB of available memory.

A separate, non-bootable storage experiment packed 54 test files and boot data into a 1,982,556,160-byte archive. All 54 files reconstructed with matching SHA-256 values. This experiment used December metadata and a 7.3.9 EAC cache with a 7.4 live kernel. The tested reader needs temporary storage and cannot boot from the compressed archive. The single-ISO requirement remains open.

### Local checks

Run from the repository root on Arch Linux. These tests use fixtures. They do not sign media or launch a Windows guest.

```sh
bash tools/content-pkgs.sh check
bash tools/test-delay-hwtier.sh
python3 -IB tools/test-winapp.py
python3 -IB tools/test-media.py
dotnet run -c Release --project windows-setup/DelayOS.Setup.Tests
```

See the [Windows app guide](docs/en/winapp-vm.md) or [한국어 안내](docs/ko/winapp-vm.md).

## 2026-12-03 (later): languages, credits, recovery session
- README.md (English) / README.ko.md with Credits and a Recovery section.
- New SDDM session "Plasma (stock, recovery)" (`delay-stock-session`, DELAY_STOCK=1 skips the DelayOS env scripts, own XDG_CONFIG_HOME ~/.config/delay-stock). Not yet tested in a real login.
- i18n: app texts use qsTr + compiled .qm (tools/i18n.py ts + lrelease). A Python QTranslator DEADLOCKS (GIL vs QML loader thread): never use one. DelayStrap verified in English in a VM. Other apps + shared widgets (toggle "켬/끔") are next.
- Boot menu Korean/English + delay-livelang; delay-postinstall switches the installed system to English/US keyboard (unverified in a real install).
- docs split into docs/ko and docs/en (en: secure-boot, eac-linux-v2, release, i18n); `docs/NAME.md` references across the repo were rewritten to docs/ko/NAME.md.
- delay-eac and delay-bench messages: English default, Korean when the locale is ko.
