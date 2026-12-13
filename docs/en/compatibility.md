# Compatibility (hardware, firmware, apps and games)

This page lists which PCs DelayOS installs and runs on, what has been tested, and what does not work.
Legend: ✅ supported and tested in a VM · ☑️ supported (configuration checked, not tested on real hardware) · ⚠️ conditional · ❌ does not work

## CPU

| Item | Status | Details |
|---|---|---|
| x86-64-v1 (SSE2 only: no SSE3/SSSE3/SSE4/POPCNT/AVX) | ✅ | The `linux-delayos` kernel uses `CONFIG_GENERIC_CPU=y`, `X86_64_VERSION=1` (PKGBUILD `_processor_opt=generic_v1`). Official Arch packages, the default DelayOS repository `[delayos]` (`-march=x86-64`), and AUR builds (`makepkg.conf.d/delayos.conf` `-march=x86-64`) are all v1. The optimized repositories (`[delayos-v3/v4/znver4]`) and `linux-delayos-v3` are enabled by `delay-cpu-opt` only on CPUs whose support it has confirmed through the glibc loader (`ld.so --help`) |
| x86-64-v2/v3/v4, Zen 4/5 | ✅ | At install time `delay-cpu-opt` detects the level and enables the matching repository (znver4 in a VM on a 9950X3D host) |
| 32-bit-only CPU (i686) | ❌ | Arch Linux supports x86_64 only |
| Cost | — | Because the kernel is v1, instructions that only exist in v3 are used through runtime branching inside the kernel (the kernel inspects the CPU and picks AVX2 memcpy, crypto, etc.). The v3/v4/znver4 repositories replace the user-space hot paths (Mesa, Qt, KWin) |

What does not work on a v1 CPU: instructions required by the games and apps themselves (many recent games need SSE4.1/AVX; Chrome and Steam need SSE3 or later). DelayOS cannot fix this.

## Firmware and boot

| Item | Status | Details |
|---|---|---|
| UEFI, Secure Boot on | ✅ | shim + DelayOS-signed GRUB/kernel, MOK enrolled once (kp2, kpers VMs) |
| UEFI, Secure Boot off | ✅ | k736 VM |
| BIOS (legacy, MBR/GPT) | ✅ | syslinux (live), GRUB i386-pc (installed) (kbios VM) |
| TPM | ✅ not required | Only the hidden Windows 11 and the anti-cheat mode check for TPM 2.0 |
| 32-bit UEFI + 64-bit CPU (Bay Trail tablets, etc.) | ❌ | The kernel supports it (`CONFIG_EFI_MIXED=y`), but the ISO has no `bootia32.efi`. Adding an ia32 GRUB to `tools/iso-secureboot.sh`, which rebuilds the ISO's Secure Boot path (shim + signed GRUB), is required (ISO build side). On an installed system, Calamares checks the firmware bitness and installs GRUB as `i386-efi` |
| Safe mode (basic graphics, nomodeset) | ☑️ | Live: "DelayOS Safe Mode" (DelayOS 안전 모드) in the BIOS syslinux menu and the UEFI GRUB menu (hold Shift while starting). Installed system: under GRUB "DelayOS Advanced Options" (DelayOS 고급 옵션), each kernel has "Safe mode: basic graphics" (안전 모드: 기본 그래픽). It boots on the firmware framebuffer without a graphics driver, and the desktop runs in software-rendering mode |
| NVMe / SATA (AHCI) / IDE (PATA) / USB | ✅ / ✅ / ☑️ / ✅ | All PATA drivers are included as modules |
| NVMe in Intel VMD / RST mode | ☑️ | The `vmd` module was added to the live initramfs (previously the disk was invisible on laptops with VMD enabled in firmware). Installed systems include it through automatic initramfs detection. RST RAID (a RAID volume spanning several disks) is visible through mdadm (IMSM), but installation was not tested: switching to AHCI in the firmware is recommended |
| Hardware RAID cards (MegaRAID, HPE Smart Array) | ☑️ | `megaraid_sas`, `hpsa` modules |

## Memory (minimum RAM)

Tested on VMware, 2 vCPUs, with the public ISO (2026.11.29) plus this round's changes (Lite bar, unsquashfs low-memory wrapper) applied to the live image:

| RAM | Live (try-out) | Install | Installed system |
|---|---|---|---|
| 8 GB / 4 GB / 3 GB / 2 GB | ✅ Plasma | ✅ | ✅ Plasma (3 GB, 2 GB: potato tier) |
| 1 GB | ✅ Lightweight session (sway, selected automatically, 483 MB used) | ✅ 225 s, after the fix. At first unsquashfs was killed by the OOM killer and the install failed (see below) | ✅ Lightweight session automatically (426 MB used) |
| 768 MB | ✅ Lightweight session | Not tested | ✅ Up to the login screen |
| 512 MB | ❌ The screen stays black and hangs (150 s). Most likely the same cause as on the installed system; needs testing on the next ISO (see below) | — | ✅ After the fix: login screen, Plasma session (430 MB in zram, 0 OOM events). Previously a black screen |

- **Floor: 768 MB live, 1 GB install, 512 MB installed system (honest values).** The cause of the 512 MB black screen was not the initramfs but MGLRU `min_ttl_ms=1000`: during boot every page is younger than 1 second, so kswapd invoked the OOM killer, which killed the render probe, plymouth, sddm, and the login-screen kwin within 5 seconds (zram was almost empty), and SDDM does not restart a dead login screen. `delay-hwtier` now enables it only after boot, and only on machines with 1.5 GB or more (docs/bughunt/area-d.md D-1). The same file is in the live image, so the live 512 MB failure is most likely the same cause, but the ISO was not rebuilt and retested.
  128 MB is impossible for this desktop distribution (the kernel + systemd + initramfs alone need more). The recovery environment (TTY) was not tested either, so no number is claimed.
- What was fixed:
  - **1 GB install failure**: Calamares' unsquashfs took 1/4 of RAM as cache and died from OOM → on the live image, when RAM is below 2.2 GB,
    `delay-firstboot` puts `/usr/lib/delayos/unsquashfs-lowmem` (48 MB cache, 1 thread) in front. The install then succeeded in the same VM.
  - **The lightweight session (sway) was in English, had broken icons, and had no install button**: the top bar was made DelayOS-specific (`/etc/delay/waybar/`: Korean,
    no icon font needed, an "Install DelayOS" (DelayOS 설치) button on the live image), Korean input (fcitx5) is started, and the logout confirmation is in Korean.
    The install button launches Calamares via sudo (sway has no polkit agent for pkexec) and renders Qt Quick in software
    (on sway, Calamares' EGL exited with "importing the supplied dmabufs failed").
- Existing behavior: below 1.5 GB the lightweight session is the default, zram is 2x RAM (below 1.5 GB), and the live image uses `copytoram=n` (the image is not loaded into RAM).

## Graphics

| GPU | Driver | Status |
|---|---|---|
| NVIDIA Turing and newer (GTX 16xx, RTX) | linux-delayos-nvidia-open (prebuilt) + 32-bit + VA-API (`libva-nvidia-driver`, added this time) | ☑️ Installed by `delay-gpu-setup`. Runtime power saving on Turing laptops |
| NVIDIA Maxwell/Pascal/Volta (GTX 750-10xx) | NVIDIA 580 legacy driver, ready-built for every DelayOS kernel ([delayos]); nouveau until it is installed | ✅ (real-PC check pending) |
| NVIDIA older than Kepler (some GTX 600/700 and below) | nouveau (+ NVK Vulkan on some Kepler and newer) | ⚠️ 470xx/390xx cannot do Wayland (GBM) properly, so they are not included |
| AMD GCN 1/2 (HD 7000, R7/R9 200) | amdgpu forced (`si_support/cik_support=1`) → RADV Vulkan | ☑️ |
| AMD GCN 3 and newer, RDNA | amdgpu + RADV | ☑️ |
| AMD older than TeraScale | radeon (OpenGL only) | ⚠️ No Vulkan |
| Intel Gen7 (Ivy/Haswell) | i915 + HASVK Vulkan | ☑️ |
| Intel Gen8+ / Xe / Arc | i915 or xe (kernel default choice) + ANV | ☑️ |
| Hybrid laptops | switcheroo-control (enabled only when there are 2 GPUs) + nvidia-prime: app menu "Run with discrete GPU" | ☑️ |
| No GPU / driver failure / VM with 3D off | Software rendering (llvmpipe) + lightweight desktop | ✅ (kbt VM, 3D off) |

## Wi-Fi, Bluetooth, sound

| Item | Status |
|---|---|
| Intel, Realtek (rtw88/rtw89, including USB RTL8821CU/8822BU/8812AU/8821AU/8852BU), MediaTek (including MT7921U), Atheros/Qualcomm | ☑️ Kernel + linux-firmware |
| Broadcom brcmfmac/brcmsmac | ☑️ |
| Broadcom BCM4360/4352/43142 (wl only) | ☑️ `delay-gpu-setup` installs `broadcom-wl-dkms` only when one of those chips is present (requires internet: wired/USB tethering). It blocks other Broadcom drivers, so it is used only on those chips |
| Broadcom b43 (BCM4306/4311/4318, etc.) | ⚠️ The firmware must be extracted from the Broadcom driver (`b43-firmware`, AUR) |
| Older Realtek USB (8812BU etc., external rtl88xx drivers) | ❌ Requires AUR DKMS (builds break often, so it is not included in the image) |
| Bluetooth | ☑️ BlueZ (no device in the VM) |
| Sound: HDA, SOF (recent laptops), USB | ✅ HDA (VM) / ☑️ sof-firmware, alsa-firmware, alsa-ucm |

## Input devices, peripherals

| Item | Status |
|---|---|
| Touchpad, touchscreen, pen tablet (Wacom) | ☑️ libinput, hid-wacom |
| 2-in-1 automatic screen rotation | ☑️ iio-sensor-proxy (added; runs only when a sensor is present) |
| Gamepads: Xbox wired (xpad), Xbox Bluetooth (xpadneo DKMS), DS4/DS5 (hid-playstation), Switch Pro/Joy-Con (hid-nintendo), Steam Controller/Deck (hid-steam), 8BitDo etc. (steam udev rules from the steam package) | ✅ xpadneo loaded (Secure Boot) / ☑️ the rest |
| Xbox wireless dongle (xone) | ❌ AUR DKMS + Microsoft firmware (cannot be redistributed) |
| Printers | ☑️ CUPS (socket-activated), driverless IPP Everywhere/AirPrint, USB IPP (ipp-usb, added) |
| Scanners | ☑️ SANE + sane-airscan (network and USB eSCL/WSD, added) + Skanpage (added) |
| Fingerprint reader | ☑️ fprintd (added; started over D-Bus only when needed) |
| Webcam | ☑️ UVC + v4l2loopback (OBS virtual camera) |

## Apps and games

| Item | Status |
|---|---|
| Steam, 32-bit libraries (multilib), Proton, ntsync | ✅ |
| Vulkan ICDs 64/32-bit (RADV, ANV, NVK, NVIDIA) | ✅ |
| Wine (wine-staging), wine-mono, wine-gecko offline (install media) | ✅ |
| Wine game video (winegstreamer): gst-plugins-good, gst-libav, 32-bit | ☑️ added |
| CJK fonts (Noto CJK; Source Han Sans names map to it), metric-compatible fonts (Liberation = Arial/Times/Courier, Carlito/Caladea = Calibri/Cambria added) | ☑️ |
| Codecs: ffmpeg, VLC, VA-API (Intel/AMD/NVIDIA) | ☑️ |
| Flatpak + Flathub | ✅ (Store install/remove) |
| AppImage (fuse2/fuse3) | ☑️ fuse2 added |
| .deb/.rpm | Distrobox/Podman (in the image) - Store-side work |
| Android apps | ✅ Waydroid (Rust binder) |
| Java | ⚠️ Not included by default (about 200 MB): use the Store or `sudo pacman -S jre-openjdk` |
| .NET / Mono | ⚠️ Only wine-mono for Wine; for Linux .NET install `dotnet-runtime` |
| File systems: exFAT, NTFS (ntfs3 + ntfs-3g), FAT, btrfs, ext4, XFS, F2FS | ✅/☑️ |
| HFS+ (macOS disks) | ⚠️ Read through the kernel `hfsplus` (journaled volumes are read-only) |
| APFS | ❌ (apfs-fuse, AUR) |
| Windows file sharing (SMB) | ☑️ File manager smb:// (kio-extras, smbclient); mounting (cifs-utils) added |

All additional packages are carried on the install media (`/delayos/pkgs`) and installed during setup; the live image size (4 GiB limit) does not grow.
A "minimal" install omits the items marked `optional` (printers, scanners, fingerprint, rotation sensor). No new resident processes are added.

## What was tested this time (VMware, headless)

| Test | Result |
|---|---|
| Emulating an x86-64-v1 CPU: masking SSE3/SSSE3/SSE4.1/SSE4.2/POPCNT/CX16/MOVBE/AVX/AVX2/BMI/FMA/F16C/LAHF/LZCNT via `cpuid.1.ecx`, `cpuid.7.ebx`, `cpuid.80000001.ecx` | ✅ Absent from the guest `/proc/cpuinfo`; glibc `ld.so --help` shows no v2/v3/v4 "supported" |
| Live ISO → Plasma desktop on that CPU | ✅ |
| Install on that CPU (179 s) → boot and login of the installed system | ✅ `delay-cpu-opt`: generic, optimized repositories off, 0 failed units, 0 core dumps, 0 SIGILL |
| RAM 1 GB / 768 MB / 512 MB | See the "Memory" table above |
| Install from the 1 GB live image (install button of the lightweight session) | ✅ (after the fix) |
| Secure Boot / BIOS / UEFI install, recovery environment, snapshots, Waydroid, game mode | ✅ Earlier round (docs/en/latency.md, docs/en/hw-tier.md, commit 8927634) |

Not tested: a real 32-bit UEFI tablet, RAID (RST) install, real Wi-Fi, Bluetooth, fingerprint, printer, and scanner devices,
hybrid laptops, NVIDIA/AMD/Intel on real hardware (the VM uses vmwgfx), and a new ISO build (this round's package and boot-menu changes will be included in the next ISO build).
