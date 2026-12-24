# DelayOS development

## 2026-12-24 · Linux 7.4 and offline recovery

[The published beta](https://github.com/delayoslinux/delayos/releases/tag/v2026.12.17-beta) uses Linux 7.3.9. The 7.4 images below are local test builds with a shared payload and different default languages. The [compact media guide](tools/compact/README.md) describes how to prepare and verify this layout.

| Test image | SHA-256 |
|---|---|
| `delayos-2026.12.24-ko-7.4-gaming-x86_64.iso` | `fd4f7e01741c40e510e56a0213ac3c982deef408473aea91dd674d79b0464778` |
| `delayos-2026.12.24-global-7.4-gaming-x86_64.iso` | `aab17d63f90baf4f0f20c9aa333f053f264efc36dd6e0bd157e147020f6eb791` |

Each file is 1,995,243,520 bytes, leaving 4,756,480 bytes below 2 GB. The live desktop, installed system and recovery use `7.4.0-1-delayos`. The separate offline anti-cheat cache still has the signed 7.3.9-1 kernel and matching NVIDIA open module. The general and EAC 7.4 recipes build with BORE and BBRv3. The NVIDIA 580 and open modules, xpadneo and v4l2loopback also built locally.

### Boot and recovery

- Both images passed signature and EFI partition checks, the Windows setup suite (136 checks each), and direct kernel mount checks at 1 GiB and 2 GiB. QEMU reached both UEFI installer screens. Each 124-second capture had zero frames with green service status lines.
- Safe graphics asks UEFI for a 1024×768 framebuffer after leaving GRUB. The BIOS menu uses VESA. In both cases VT1 stays graphical and the other consoles remain available. This fixes a scrambled virtual display and exposed status messages seen in testing.
- The recovery menu uses the existing DRM driver and a small set of pre-rendered characters. It supports the keyboard and mouse, shows the target system, and retains the previous text menu on F8. The recovery tools and default cancellation of destructive prompts are unchanged.
- The recovery tests used isolated copies of an installed disk. A clean check reported 1,179 packages and zero damaged files. A second copy with one file changed was repaired using an exact package from the local cache. A follow-up check passed, and restoring the pre-repair snapshot brought back the same file difference.

### Final installation tests

| QEMU guest | Korean | Global |
|---|---|---|
| Standard UEFI boot, 4,200 MiB | 126 sampled screen changes | 129 sampled screen changes |
| USB safe graphics, 1024×768 | UEFI and NVMe, 74 screen changes | Legacy BIOS, 68 screen changes |
| Offline install on empty 80 GiB disks | Booted without ISO | Booted without ISO |
| Recovery from the installed partition | 1,179 packages checked, 0 damaged | 1,179 packages checked, 0 damaged |
| Built-in applications | 13 launched, no core dumps | 13 launched, no core dumps |

The boot captures sampled the screen about every 320 ms for 124 seconds in standard mode and 101 seconds after choosing safe graphics. None of the 397 retained frames showed the previous repeated stripe pattern or green service messages. This check can miss brief transitions between samples.

- The Korean ISO also reached the live desktop with Secure Boot enabled in OVMF and the project certificate enrolled in the test firmware. A disposable copy of the Korean installation completed the full reset and booted into a new account. Korean keyboard input round-tripped through the clipboard.
- The global installation downloaded the Flathub catalog and icons over a virtual network. All network tests ran separately from the offline installations. The Windows VM launcher remains removed.

### Additional VM tests during development

- An earlier build with the same live filesystem completed an offline BIOS installation at 1,152 MiB and booted without its USB medium.
- 32-bit and 64-bit Windows test programs ran under Wine and Proton. Proton logged a missing `amdxcffx64.dll`. No hardware Vulkan device was available. The tests do not establish game, online anti-cheat, physical GPU, motherboard or sub-millisecond latency compatibility.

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
python3 -IB recovery/ui/test-ui.py
dotnet run -c Release --project windows-setup/DelayOS.Setup.Tests
```


## 2026-12-03 (later): languages, credits, recovery session
- README.md (English) / README.ko.md with Credits and a Recovery section.
- New SDDM session "Plasma (stock, recovery)" (`delay-stock-session`, DELAY_STOCK=1 skips the DelayOS env scripts, own XDG_CONFIG_HOME ~/.config/delay-stock). Not yet tested in a real login.
- i18n: app texts use qsTr + compiled .qm (tools/i18n.py ts + lrelease). A Python QTranslator DEADLOCKS (GIL vs QML loader thread): never use one. DelayStrap verified in English in a VM. Other apps + shared widgets (toggle "켬/끔") are next.
- Boot menu Korean/English + delay-livelang; delay-postinstall switches the installed system to English/US keyboard (unverified in a real install).
- docs split into docs/ko and docs/en (en: secure-boot, eac-linux-v2, release, i18n); `docs/NAME.md` references across the repo were rewritten to docs/ko/NAME.md.
- delay-eac and delay-bench messages: English default, Korean when the locale is ko.
