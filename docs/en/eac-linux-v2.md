# Anti-Cheat Mode (Easy Anti-Cheat Linux v2)

On October 14, 2026, Epic announced Easy Anti-Cheat (EAC) Linux v2. EAC v2 games run only if the PC meets all 8 conditions below. If the conditions are not met, the game shows an error message and exits. Your account is not banned.

DelayOS provides a separate boot entry that meets these conditions, **"DelayOS (Anti-Cheat Mode)"** (안티치트 모드). Day to day you keep using normal mode (`linux-delayos`) as you do now, and boot into anti-cheat mode only when you play EAC games.

> **One thing still outstanding (DelayOS has to resolve it):** EAC accepts only kernels signed with a "well-known key" approved by Epic. The keys approved right now are Canonical (Ubuntu), Fedora, Universal Blue, Debian, openSUSE, SUSE, Rocky Linux, AlmaLinux, and the Microsoft UEFI CA. The DelayOS key has been submitted to Epic for approval (linux-gaming@epicgames.com). **Until it is approved, EAC games refuse to run even if you complete all the setup below.** The approval status is shown on the "App Support → Anti-Cheat (EAC Linux v2)" card (앱 지원 → 안티치트) in the Settings app. In the meantime, keep enjoying other games in normal mode (`linux-delayos`).


## Why there is only the DelayOS kernel

Rounds 15 to 17 also offered a second way: booting CachyOS's own EAC kernel, signed with CachyOS's key. Since round 18 DelayOS ships only its own signed kernel (`linux-delayos-eac`). Booting another distribution's kernel means the anti-cheat mode does not run DelayOS's kernel settings, and DelayOS cannot fix or update what it did not build. While Epic reviews the DelayOS key, we would rather keep everything you run made and signed by DelayOS.

## What is prepared

| Epic requirement | In DelayOS |
|---|---|
| 1. Kernel and all kernel modules signed with a well-known key | `linux-delayos-eac` kernel: signs the kernel image and all modules (including the NVIDIA open modules and r8125) with the DelayOS key. Unsigned modules are not loaded. |
| 2. TPM 2.0 | A PC feature. Turn it on in the BIOS. |
| 3. Secure Boot, only well-known keys in the boot chain | Microsoft-signed shim → DelayOS-signed GRUB (or systemd-boot) → DelayOS-signed kernel. The DelayOS certificate is enrolled as a MOK. |
| 4. Measured Boot | The firmware and GRUB (tpm module) / systemd-boot record to the TPM. |
| 5. IOMMU on, not in passthrough mode | Kernel defaults and the boot options `iommu.passthrough=0 intel_iommu=on`. It must also be enabled in the BIOS. Handheld gaming devices (Steam Deck, ROG Ally, etc.) do not need it. |
| 6. Kernel lockdown integrity mode | Kernel configuration and the boot option `lockdown=integrity` |
| 7. kexec blocked | Boot option `sysctl.kernel.kexec_load_disabled=1` |
| 8. BPF LSM active | Boot option `lsm=landlock,lockdown,yama,integrity,bpf` |

EAC does not install a kernel module. When you first run a game, the game asks to install the EAC system service (systemd), and this service runs only while an EAC game is running.

## Setup

### 1. Install anti-cheat mode

In the Settings app, go to App Support → Anti-Cheat (EAC Linux v2) and click **Set up** (설정), or in a terminal (Konsole):

```bash
delay-eac setup
```

After asking for the administrator password, it automatically does the following.

- Installs the `linux-delayos-eac` kernel (and `linux-delayos-eac-nvidia-open` too if there is an NVIDIA graphics card)
- Installs the Microsoft-signed shim and the DelayOS-signed bootloader on the EFI partition (`EFI/DELAYOS_SB`) and adds the UEFI boot entry "DelayOS Secure Boot" at the top
- Adds **"DelayOS (Anti-Cheat Mode)"** to the boot menu (GRUB / systemd-boot)
- Requests MOK enrollment of the DelayOS certificate. At this point you choose a **one-time password** (digits and lowercase English letters recommended; it is used only once, at the next reboot).

### 2. Reboot and enroll the certificate (once)

After rebooting, a blue screen (MokManager) appears. Press any key within 10 seconds, then:

**Enroll MOK → Continue → Yes → enter the password → Reboot**

### 3. BIOS settings (once)

During boot, press `Del` or `F2` to enter the BIOS, and:

- **Turn on Secure Boot.** Leave the OS type as "Windows UEFI mode". If there is an item like "Allow Microsoft 3rd Party UEFI CA", turn it on (it is often off on the latest Windows 11 laptops).
- **Turn on TPM 2.0.** It is called "PTT" on Intel and "fTPM" on AMD.
- **Turn on IOMMU.** It is called "VT-d" on Intel and "AMD-Vi" or "IOMMU: Enabled" on AMD.
- On MSI motherboards, set "Secure Boot Preset" to "Maximum Security" (on older firmware, set "Image Execution Policy" to "Deny Execute").
- If the PC does not boot after you turn on Secure Boot, update the BIOS to the latest version. From 2026 on, shim is signed with the "Microsoft UEFI CA 2023", so older firmware without this certificate may not boot it (it is added by Windows Update or a BIOS update).

### 4. Boot into anti-cheat mode

In the boot menu, choose **"DelayOS (Anti-Cheat Mode)"**. To restart into it right away, use `delay-eac boot` (or the button in the Settings app). The `linux-delayos-eac` entry shown under Advanced options lacks the required boot options, so it does not pass the EAC check.

### 5. Check

```bash
delay-eac status
```

It shows each of the 8 conditions as "met / not met / after boot". The card in the Settings app shows the same result.

## What changes in anti-cheat mode

- Hibernation is not available. Suspend works.
- Modules built for the normal kernel (`linux-delayos-xpadneo`, `-v4l2loopback`) and unsigned DKMS modules (VirtualBox/VMware host modules, etc.) are not loaded. Xbox controllers work with the kernel's default driver.
- Undervolting/tuning tools that use `/dev/mem` or MSR writes do not work.
- Normal mode (`linux-delayos`) changes in no way. However, **if you turn on Secure Boot, only the DelayOS-signed entry (anti-cheat mode) and Windows will boot.** Normal mode and `linux-lts` are kernels without kernel lockdown, so they are not signed with the DelayOS key and boot only while Secure Boot is off. When Secure Boot is on, GRUB automatically selects anti-cheat mode as the default entry. Anti-cheat mode is fine for everyday use (including the NVIDIA driver and the r8125 wired LAN).
- **You do not need to turn on Secure Boot until Epic approves the key.** Until approval, EAC games will not run anyway, so keep Secure Boot off and play all your games in normal mode (`linux-delayos`) as you do now. It is fine to do the installation and certificate enrollment in advance.
- NVIDIA: the NVIDIA modules of anti-cheat mode must match the version of the system's `nvidia-utils` exactly. They are updated together by DelayOS updates.


## Fortnite (Epic Games Launcher)

On December 2, 2026, Epic is distributing a new launcher for Linux (Preview) as an AppImage (https://launcher.epicgames.com). Fortnite is installed from this launcher and runs through Proton. On DelayOS, without administrator privileges:

```bash
delay-eac launcher          # download and install (~/.local/share/delayos/epic, adds 'Epic Games Launcher' (에픽게임즈 런처) to the app menu)
delay-eac launcher --run    # run right after installing
```

Installing the launcher does not depend on Epic's key approval. Fortnite (EAC v2) runs only when you boot with the 8 conditions above met and a kernel signed with a key Epic knows (Epic announcement of 2026-12-02: Secure Boot `enabled with a key we recognize`).

## Reverting

- If you choose a normal entry in the boot menu, you are in normal mode as before.
- To remove the anti-cheat entry: `sudo rm /etc/grub.d/42_delayos-eac && sudo grub-mkconfig -o /boot/grub/grub.cfg` (for systemd-boot, delete `/boot/loader/entries/delayos-eac.conf`), and for the kernel `sudo pacman -Rns linux-delayos-eac`.
- To remove the DelayOS certificate enrollment: `sudo mokutil --delete /usr/share/delayos/secureboot/delayos-sb-ca.cer`, then reboot and approve it in MokManager.

## Removing the old CachyOS mode (installs from rounds 15 to 17)

If you set up the CachyOS-signed kernel mode before, the anti-cheat card in Settings shows a **Remove** button, and `delay-eac status` prints a line about it. Or:

```bash
sudo delay-eac remove --cachyos
```

This deletes the firmware entry "CachyOS EAC", `linux-cachyos-eac` and its module packages, `cachyos-eac-signing-key`, and `EFI/cachyos-eac`, `/<machine-id>/linux-cachyos-eac` and `loader/entries/cachyos-eac.conf` on the EFI partition. Normal DelayOS and GRUB are unchanged.

The CachyOS EAC CA and your own sbctl keys stay in the firmware (they start nothing on their own). To put the firmware back as it was, choose **Restore Factory Keys** in the BIOS. The factory keys include Microsoft's, so Windows and the DelayOS Secure Boot path (shim) keep booting.
