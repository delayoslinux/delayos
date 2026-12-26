# Using DelayOS with Secure Boot On

The installation USB supports UEFI Secure Boot. If the PC does not yet trust the DelayOS certificate, you may see a key enrollment prompt on first boot. The same enrollment applies to later boots while the PC retains the certificate and the signing authority stays the same.

## Before booting

Verify your [ISO against its SHA-256 file](../../README.md). Both the Korean and global images include the same public certificate.

| December 24, 2026 beta | Expected value |
|---|---|
| File | `delayos-general-ca.cer` |
| Certificate name | `DelayOS General Boot CA 2026` |
| Certificate SHA-256 | `18f6776889fa13ca8694c63d93e58d66594b4d221f80e70894b730bde934808b` |

If you can read the certificate file, run `sha256sum delayos-general-ca.cer` or `Get-FileHash .\delayos-general-ca.cer -Algorithm SHA256` in its directory. The fingerprint above applies to the certificate file only. Stop if either checksum differs or you cannot verify the source.

The blue screen belongs to `MokManager`, which runs before the installer. On the **Select Key** screen, `ARCHISO_EFI` is the USB partition label. Select that partition to see the certificate file.

## Making the USB

The table describes how different USB writing tools lay out the files. Boot options depend on the PC and its firmware.

| Tool | Setting | Resulting USB |
|---|---|---|
| **Rufus** | "Write in ISO Image mode (Recommended)" (ISO 이미지 모드로 쓰기(권장)) | The ISO's files are copied into a single FAT32 partition. Both GPT and MBR partition schemes work |
| **Rufus** | "Write in DD Image mode" (DD 이미지 모드로 쓰기) | The ISO is written as it is |
| balenaEtcher, `dd`, GNOME Disks, etc. | (no settings) | The ISO is written as it is |
| Ventoy | Copy the ISO file to the Ventoy USB | See the Ventoy entry in "Frequently asked questions" below |

If Rufus asks whether to write in ISO mode or DD mode, **either choice works.**

> With the previous ISO (the live image file `airootfs.sfs` was 5.5GB), **a USB made in Rufus's ISO mode did not boot on a real PC.**
> FAT32 holds only up to 4GB per file, so Rufus instead builds the USB from an NTFS partition and a small bridging bootloader called `UEFI:NTFS`,
> and in the firmware's boot menu that USB appeared as two entries, "Partition 1" and "Partition 2", and neither one started.
> The current ISO has **every file under 4GB**, so Rufus makes a plain FAT32 USB (one partition), and the firmware runs `\EFI\BOOT\BOOTx64.EFI` (shim) directly.
> Check that the "File system" (파일 시스템) shown in Rufus is **FAT32** (do not change it to NTFS).

## First boot: enrolling the DelayOS key (once per PC)

Use these steps only for the first enrollment from verified DelayOS media. Use the arrow keys and Enter. If you only see a manufacturer warning, consult the troubleshooting table below.

**1. If `Verification failed: (0x1A) Security Violation` appears, press Enter (`OK`)**

![Step 1: Verification failed screen](../assets/secure-boot/01-verification-failed.png)

**2. On the `Shim UEFI key management` screen, press any key** (within 10 seconds. If you miss it, the PC restarts and you get step 1 again.)

![Step 2: Shim UEFI key management, Press any key](../assets/secure-boot/02-press-any-key.png)

**3. Choose `Enroll key from disk` and press Enter**

![Step 3: Perform MOK management menu](../assets/secure-boot/03-enroll-key-from-disk.png)

**4. In the list, choose the DelayOS USB (`ARCHISO_EFI`), then choose the file `delayos-general-ca.cer`**

![Step 4: Select the volume](../assets/secure-boot/04-select-volume.png)

![Step 4: Select delayos-general-ca.cer](../assets/secure-boot/05-select-cer.png)

**5. `Continue` → `Yes` → `Reboot`**

![Step 5: Enroll MOK, Continue](../assets/secure-boot/06-continue.png)

![Step 5: Enroll the key(s)? Yes](../assets/secure-boot/07-yes.png)

![Step 5: Reboot](../assets/secure-boot/08-reboot.png)

The PC restarts, and this time DelayOS boots. It does not ask for a password.

In short: **Enter → any key → `Enroll key from disk` → `delayos-general-ca.cer` on the USB → `Continue` → `Yes` → `Reboot`.**

### After that

- The installed system uses the same certificate as the USB. You only need to enroll it again if the PC loses the enrollment or the certificate changes.

- Check: in a terminal, `mokutil --sb-state` → `SecureBoot enabled`.
- To remove the enrollment: `sudo mokutil --delete /usr/share/delayos/secureboot/general/delayos-general-ca.cer`, then restart (confirm on the blue screen).
  After removal, DelayOS will not boot with Secure Boot on.

### Frequently asked questions

| Situation | Solution |
|---|---|
| No blue screen; only a manufacturer message such as "Secure Boot Violation" or "Invalid signature" appears and it stops | That PC's firmware is set not to trust Microsoft's "3rd Party UEFI CA" (the default on some laptops: Lenovo "Allow Microsoft 3rd Party UEFI CA", and similar items on Dell/HP/Surface). Turn that item on in the BIOS. Leave Secure Boot itself on. |
| In step 4, several USBs appear in the list | Choose the one labeled `ARCHISO_EFI` (or the USB device path). If you can see `delayos-general-ca.cer` in the top folder, it is the right one. For a USB made with Rufus's "ISO mode" or by file copy, it is in the top folder under the USB's name (`DELAYOS_…`). |
| You pressed `Continue boot` by mistake | It is not enrolled and "Verification failed" appears again. Just start again from step 1. |
| "Verification failed" keeps appearing even after enrolling | A BIOS update or "Restore factory keys" can erase the enrollment. Enroll again. If that still does not work, see the "SBAT" section below. |
| USB made with Ventoy | It boots (verified in a virtual machine with Ventoy 1.1.18: BIOS, UEFI, UEFI + Secure Boot). On a PC with Secure Boot on, first do Ventoy's own key enrollment (Ventoy's documentation, "Enroll Key": `ENROLL_THIS_KEY_IN_MOKMANAGER.cer`), and after that DelayOS starts in Ventoy's way. On this path the DelayOS key enrollment screen does not appear, so if you want to **install** with Secure Boot on, a USB made with Rufus (ISO mode or DD mode), balenaEtcher, or `dd` is recommended (if you install from Ventoy, the first boot of the installed DelayOS shows the `Enroll MOK` → `Continue` → `Yes` → password `delayos` screens. This combination has not been verified). |
| Rufus made it as "NTFS", or the USB appears as "Partition 1 / Partition 2" and stops at a `grub>` prompt | This happens when an ISO containing a file larger than 4GB (the previous DelayOS ISO, or a personal ISO that includes a Windows ISO of 4GB or more) is written in ISO mode. Rufus builds it as NTFS + `UEFI:NTFS`, and on that path the signed GRUB cannot find its own configuration file. Make it again from the new ISO, or write in DD mode. |
| You want to use EAC Linux v2 (anti-cheat mode) | Under Epic's rules, the condition cannot be met while the general key is enrolled. The general key is a different CA than the anti-cheat key, and Epic requires every enrolled MOK to be a well-known key (`delay-eac status` shows it as an unknown MOK). Remove the general CA with `sudo mokutil --delete /usr/share/delayos/secureboot/general/delayos-general-ca.cer` and boot only the anti-cheat entry (`linux-delayos-eac`). |

## How it works

DelayOS has no bootloader signed directly by Microsoft, so like most distributions it uses the **shim + MOK** approach.

```
Firmware (trusts the Microsoft UEFI CA)
  └─ \EFI\BOOT\BOOTx64.EFI   shim (Microsoft-signed, Fedora shim from the shim-signed package)
       ├─ \EFI\BOOT\mmx64.efi   MokManager (key enrollment screen)
       └─ \EFI\BOOT\grubx64.efi  GRUB (signed with the DelayOS general key, includes SBAT, built-in modules, TPM measurement)
            └─ /arch/boot/x86_64/vmlinuz-linux-delayos   Kernel (signed with the DelayOS general key. GRUB verifies it through shim)
                 └─ initramfs → live system (initramfs and squashfs are not subject to signature verification: the usual scope of GRUB+shim)
```

- shim verifies GRUB, and GRUB verifies the kernel, with the **key enrolled on this PC (MOK)**. The `delayos-general-ca.cer` enrolled above is that key (a public certificate).
- The install USB and the installed system use the **same signed files** (`grubx64.efi` and the signed kernel from the `delayos-sb-general` package). That is why enrollment is once per PC.
- The USB contains only the public certificate. The private key used for signing exists only on the build server and is not included in the repository, the ISO, or any package.
- On UEFI with Secure Boot off, the same path (shim → GRUB → kernel) boots as it is without verification. On BIOS (legacy), it boots with syslinux as before.
- On the December 24 UEFI USB, GRUB waits one second with its menu hidden. Press **F4** or **Esc** during that second to select safe graphics or change languages. Holding Shift also works on firmware that reports key state.
- When Secure Boot is on (shim lock), GRUB does not open font files on disk (`prohibited by secure boot policy`). So the Korean font (GNU Unifont) and a small `grub.cfg` are inside the signed GRUB image (memdisk). Because the image with a memdisk has a `prefix` starting with `(memdisk)/boot/grub`, the `grub.cfg` inside it hands over to `EFI/DelayOS/grub.cfg` on the partition that was booted. In the 2026.11.26 build, which had no font, the boot menu on PCs with Secure Boot on showed English and `?` boxes, and the error above was briefly visible when the install USB started.

### The installed system

When you install with Secure Boot on, the installer (Calamares's `delayos_winsetup` step → `delay-winsetup sb-install`) right after installing the bootloader
places shim, MokManager, the signed GRUB, and the certificate in `EFI/DelayOS/` and `EFI/BOOT/`, puts `/boot/vmlinuz-linux-delayos` in place as the signed image,
and makes the firmware boot entry "DelayOS" point to shim. If the key is already enrolled on this PC (`mokutil --test-key`), it does not submit the enrollment request again.

- When the kernel is updated, a pacman hook (`95-delay-sb-kernel.hook`) puts the signed image back in `/boot`.
- Only `linux-delayos` is signed. The fallback kernel `linux-lts` and kernels you install yourself do not boot with Secure Boot on, so
  when Secure Boot is on they do not appear in the boot menu ("DelayOS Advanced Options" (DelayOS 고급 옵션) and "Boot previous state" (이전 상태로 부팅)). GRUB decides at boot time (`shim_lock`),
  so if you turn Secure Boot off they appear again. The fallback boot to use with Secure Boot on is the `linux-delayos` entry under "Boot previous state".
- A PC installed with Secure Boot **off** is installed with an unsigned GRUB as before. If you want to turn it on later, run `sudo delay-winsetup sb-setup` once
  (if the key is not enrolled, on the next startup on the blue screen: `Enroll MOK` → `Continue` → `Yes` → password `delayos` → `Reboot`).

## For people who build

1. General signing key (once): `sudo tools/make-delayos-general-key.sh` → `/root/delayos-keys/delayos-general-*`. Move the CA private key offline. **If you change the key, every user has to enroll again.**
2. `sudo ./build.sh`. If the key is present:
   - It builds the `delayos-sb-general` package (the signed GRUB and kernel, and the public certificate). The private key is copied into the build user's temporary folder only at this point and then deleted.
   - `tools/iso-secureboot.sh` rewrites the ISO made by `mkarchiso`: it rebuilds the EFI partition image from shim + MokManager + the signed GRUB + `grub.cfg` + the certificate,
     replaces the ISO's kernel with the signed image, and adds `/delayos-general-ca.cer`. BIOS boot (syslinux) and the volume UUID and label stay the same. This step does not need the private key.
     For tools like Ventoy that start an ISO file with their own GRUB, it also adds a plain `/boot/grub/grub.cfg` (one entry with the kernel and initramfs). Because mkarchiso's systemd-boot entries (`/loader`) are removed,
     without this file Ventoy cannot find the initramfs it needs to patch in. DelayOS's signed GRUB does not read this file (it reads only `/EFI/DelayOS/grub.cfg`).
   - If the published `[delayos]` repository has a `delayos-sb-general` built with the current kernel, it downloads that package (it is already signed) and does the same thing ([packaging.md](../ko/packaging.md) (Korean), "Rebuilding the ISO on a new build machine").
   - **Without the key the build stops at the very start** (release ISOs are always signed). For tests only: `sudo ./build.sh --unsigned` (or `DELAYOS_UNSIGNED=1`): the file name and volume label get `UNSIGNED` (`delayos-…-UNSIGNED-x86_64.iso`, `DELAYOS_YYYYMM_UNSIGNED`) and it boots with Secure Boot off only. Never publish it.
     If the key is there but the ISO still ends up unsigned (e.g. `shim-signed` (AUR) was not built), the ISO is renamed `…-UNSIGNED-x86_64.iso` and the build fails.
     The build VM (`tools/vm/build-vm.ps1 build`) checks the three files in `/root/delayos-keys` before it starts, too (`/root` of that VM is RAM, so the keys are gone after a power-off: suspend it instead).
3. You can also apply it later to an ISO that is already built (when you have a `delayos-sb-general` package built with that ISO's kernel):
   ```bash
   sudo tools/iso-secureboot.sh --iso delayos-YYYY.MM.DD-x86_64.iso --out delayos-sb.iso \
        --sb-pkg delayos-sb-general-*.pkg.tar.zst --shim-pkg shim-signed-bin-*.pkg.tar.zst \
        --opts "$(grep -o "^LIVE_OPTS='.*'" build.sh | cut -d"'" -f2)"
   ```
4. Check: verify `grubx64.efi` and the kernel with `sbverify --list` / `sbverify --cert delayos-general-ca.crt`, and verify actual booting in a virtual machine (Secure Boot on).
   After rebuilding `delayos-sb-general`, in a virtual machine (Secure Boot on) be sure to check (1) that it boots immediately when no key is pressed (if it stops at a `grub>` prompt, the memdisk's `grub.cfg` is missing), and (2) that the boot menu opened with Esc is in Korean.

### Every file under 4GiB (Rufus ISO mode, FAT32)

Tools that **copy** the ISO's files to the USB, like Rufus's "ISO mode", make a FAT32 partition. FAT32 holds only up to 4GiB − 1 byte per file.
If there is a larger file, Rufus switches to an NTFS partition + the `UEFI:NTFS` bridging bootloader, and that USB does not start on many PCs (especially with Secure Boot on).
So we keep every file in the ISO under 4GiB.

- **What was taken out of the live image (`arch/x86_64/airootfs.sfs`) is carried separately in the USB's `/delayos` folder.**
  - `/delayos/pkgs/`: packages that go into the installed system but are not needed in the live session (for example Wine, the Delay Engine's Proton, printer, scanner and other hardware helpers, metric-compatible fonts) and
    their dependencies. It is in the form of a small pacman repository (`*.pkg.tar.zst`, `delayos-medium.db`, `install.list`), and the list is `profile/packages-medium.x86_64`.
    The installer installs from here right after copying the image (`delay-postinstall` → `/usr/lib/delayos/delay-medium install`). **No internet is needed**, and the versions are those from the same point in time as the image.
    If you choose "Minimal install" in the installer, packages marked `optional` are skipped. Packages that could not be installed because the USB could not be read are downloaded and installed
    by `delay-medium-apps.service` on the first boot with an internet connection, which shows a notification.
  - `/delayos/recovery/`: the recovery environment "DelayOS Recovery" (DelayOS 복구) (about 400MB, uncompressed). In the live system, `/usr/share/delayos/recovery/image` is a link pointing to this folder,
    and the installer copies the files themselves into the installed system.
- Image compression is zstd level 19 (1MiB blocks). Decompression speed is the same as level 9 and it is about 8% smaller.
- At the end, `build.sh` checks the size of every file in the ISO with `tools/iso-medium.sh --check`. If any file is 4GiB or larger, **the build fails**, and it warns if `airootfs.sfs` exceeds 3.9GiB.
  In that case, move more packages to `profile/packages-medium.x86_64` (do not move what the live session and installer use, `docker`, which creates the group the live user belongs to, or the kernel and drivers).
- The live boot option is `copytoram=n`. When the image is under 4GiB and there is plenty of memory, archiso copies the whole image into RAM and then lets you remove the USB (`copytoram=auto`),
  but then booting gets a few minutes slower and the installer cannot read the image, kernel, and `/delayos` on the USB.
- How the media is found on a USB made by file copy: GRUB looks for the volume that has the marker file `/boot/<ISO UUID>.uuid` (`search --file`), and passes that volume's filesystem UUID (for FAT32, the volume serial number)
  to the kernel as `archisosearchuuid=`, and the marker file as `archisosearchfilename=`. If archiso cannot find it by UUID, it looks for the marker file on all partitions. BIOS (syslinux) boot finds it the same way.
  Because it does not rely on the ISO 9660 label or UUID, it does not matter if Rufus truncates the label to 11 characters or changes it to uppercase.

### SBAT (bootloader revocation list)

shim refuses to run a GRUB whose SBAT generation number is lower than the revocation level (SbatLevel) stored on the PC.

- Arch's `/usr/share/grub/sbat.csv` says `grub,4`, but the latest level of shim 16 (2025051000) revokes anything below `grub,5`.
  `delayos-sb-general` writes the generation GRUB itself knows (the "Global SBAT level" at build time). Check the `SBAT: this GRUB is generation N` line in the build log.
- Every time you upgrade shim or GRUB, in a virtual machine run `sudo mokutil --set-sbat-policy latest` and then restart twice (check with `mokutil --list-sbat-revocations`) to see whether it boots.
- If shim itself is revoked (a new SBAT level requires `shim,5` or higher), the ISO has to be rebuilt with a new `shim-signed`. On installed systems, `sudo delay-winsetup sb-setup` puts the new shim back in place.

### Known limitations

- Both December 24 ISOs include a `BOOTx64.EFI` with Microsoft UEFI signatures from the 2011 and 2023 certificate chains. Fedora signs `mmx64.efi`, the MokManager program. Boot support also depends on the trust and revocation lists on the PC.
- PCs that turn "Microsoft 3rd Party UEFI CA" off by default (Secured-core laptops, etc.) need that item turned on in the BIOS. This does not mean turning Secure Boot off.
- These checks cover x86-64 UEFI. Secure Boot on 32-bit UEFI remains untested.
- The initramfs and the kernel command line are not verified (it is not a unified kernel image, UKI). The regular `linux-delayos` does not enforce kernel lockdown. The purpose of this setup is "you do not have to turn Secure Boot off", not a tamper-proof chain.
