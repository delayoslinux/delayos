# DelayOS development

## 2026-12-24 · Linux 7.4 and offline recovery

[The published beta](https://github.com/delayoslinux/delayos/releases/tag/v2026.12.17-beta) uses Linux 7.3.9. The Korean 7.4 gaming ISO below is a local test build. The [compact media guide](tools/compact/README.md) describes how to prepare and verify this layout.

| Local build | Value |
|---|---|
| File | `delayos-2026.12.24-ko-7.4-gaming-x86_64.iso` |
| Size | 1,995,243,520 bytes, 4,756,480 bytes below the 2 GB limit |
| SHA-256 | `395046d4d3a42e943c17e6653238b8eaf522b50afc89b5a3393312fd0ecf1c07` |
| Live and installed kernel | `7.4.0-1-delayos` |
| Offline anti-cheat cache | Signed 7.3.9-1 kernel and matching NVIDIA open module. The separate 7.4 EAC build remains under test. |

### Boot and installation

- Booted the ISO in QEMU with UEFI optical media and 7 GiB of RAM, then with legacy BIOS, emulated USB storage and 3.5 GiB. Both reached the Korean installer. The captured live boot frames showed no green systemd status lines. The Windows app VM launcher is removed.
- Installed offline on an empty 80 GiB virtual disk through the UEFI installer. The installed package database contained Steam, Wine Staging, Wine Mono and Gecko, Proton, GameMode, Gamescope and MangoHud. No deferred package list remained.
- Detached the ISO and booted the installed system to the login screen and the independent `DELAYOS-RE` partition to its Korean recovery menu on separate disk overlays. Reset and data restoration were outside this test.
- Reconstructed 59 files and checked the recovery kernel reference, gaming runtime, 50 package archives and 24 requested packages. The Windows setup tests passed 136 checks on this image.
- Mounted the live filesystem with 1 GiB on PC/qemu64 and Q35/KVM and with 2 GiB on Q35/Nehalem using direct kernel boot. These checks end before the desktop starts.
- Verified the general kernel and GRUB EFI signatures against the project certificate. Physical Secure Boot, graphics drivers, game compatibility and input latency still require hardware tests. The general and EAC 7.4 builds include BORE and BBRv3. The NVIDIA 580 and open modules, xpadneo and v4l2loopback also built locally.

### Earlier initramfs measurements

| Live initramfs | Bytes | Median guest time | Available memory |
|---|---:|---:|---:|
| XZ | 55,768,212 | 1.885 s | 711,300 KiB |
| XZ with x86 BCJ | 55,635,324 | 1.888 s | 711,696 KiB |
| BCJ with modules and firmware expanded before packing | 48,441,596 | 2.689 s | 634,272 KiB |

Each row covers five runs on the same 1 GiB KVM guest. The timer ended at shutdown after an initramfs mount check, including a fixed 0.5 s console wait. It does not measure time to the desktop. The selected BCJ filter saved 132,888 bytes. The two images had identical early archives and the same files, apart from the compression options recorded in `buildconfig`. The smaller third image cost about 75 MiB of available memory.

### Local checks

Run from the repository root on Arch Linux. These tests use fixtures. They do not sign media or write to physical disks.

```sh
bash tools/content-pkgs.sh check
bash tools/test-delay-hwtier.sh
python3 -IB tools/test-media.py
dotnet run -c Release --project windows-setup/DelayOS.Setup.Tests
```


## 2026-12-03 (later): languages, credits, recovery session
- README.md (English) / README.ko.md with Credits and a Recovery section.
- New SDDM session "Plasma (stock, recovery)" (`delay-stock-session`, DELAY_STOCK=1 skips the DelayOS env scripts, own XDG_CONFIG_HOME ~/.config/delay-stock). Not yet tested in a real login.
- i18n: app texts use qsTr + compiled .qm (tools/i18n.py ts + lrelease). A Python QTranslator DEADLOCKS (GIL vs QML loader thread): never use one. DelayStrap verified in English in a VM. Other apps + shared widgets (toggle "켬/끔") are next.
- Boot menu Korean/English + delay-livelang; delay-postinstall switches the installed system to English/US keyboard (unverified in a real install).
- docs split into docs/ko and docs/en (en: secure-boot, eac-linux-v2, release, i18n); `docs/NAME.md` references across the repo were rewritten to docs/ko/NAME.md.
- delay-eac and delay-bench messages: English default, Korean when the locale is ko.
