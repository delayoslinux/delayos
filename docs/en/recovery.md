# Recovery: snapshots, the DelayOS recovery environment, delay-deploy

The 7.4 beta recovery menu supports the mouse and arrow keys. Press F8 for the text menu. Before resetting, check the selected disk and back up your files to another device.

This page describes three things you can use when DelayOS breaks.

| Feature | Closest thing in Windows | Tool |
|---|---|---|
| System snapshots, "boot to a previous state" | System Restore points | `delay-snapshot` (snapper, snap-pac, grub-btrfs) |
| DelayOS Recovery (recovery environment) | Windows RE, "Advanced startup options", "Reset this PC" | recovery partition `DELAYOS-RE`, `delay-recovery-ctl` |
| Deployment tool | `bcdboot`, `dism /apply-image`, `reagentc` | `delay-deploy` |

In Settings they are gathered under **Settings › System › Recovery**.

## At a glance

```
Disk (GPT)
├─ EFI system partition   /boot/efi   EFI/DelayOS/grubx64.efi, EFI/DelayOS/recovery.efi, EFI/BOOT/BOOTX64.EFI
├─ DelayOS (btrfs)
│    @            system (/). /boot is here too
│    @home        /home             ┐
│    @cache       /var/cache        │ data that is not included in snapshots
│    @log         /var/log          │ and stays as it is when you roll back
│    @docker      /var/lib/docker   ┘
│    @snapshots   /.snapshots       snapshots (snapper format: <number>/snapshot, <number>/info.xml)
│    @factory     read-only copy from right after install (the source for "Reset this PC")
├─ (optional) hidden Windows partition set up by an older DelayOS installer. Recovery features never touch it
└─ DELAYOS-RE (ext4, 2 GiB)   recovery environment. At the very end of the disk. Not visible in the file manager
```

If the system partition is not btrfs (you chose ext4/xfs during install), there are no snapshots, no reset, and no recovery partition. Even then you can fix booting with `delay-deploy boot` from the install USB.

## 1. System snapshots

### When they are created

- **Right before and right after a pacman operation** (snap-pac): one pair for each app install, removal, or update. The latest 10 are kept, plus up to 6 more of those involving important packages such as the kernel.
- **Once a day** (`delay-snapshot-daily.timer`): the last 5 days and 2 weeks (one per week) are kept.
- **Right before a rollback/reset**: "State before rollback" (되돌리기 전 상태), "State before reset" (초기화 전 상태). This lets you get back if you rolled back by mistake.
- **Manually**: Settings › System › Recovery › "Create snapshot" (스냅샷 만들기), or `sudo delay-snapshot create -d "description"`. Snapshots you create manually are kept until you delete them.

Cleanup is done by `snapper-cleanup.timer`, and the limits are in `/etc/snapper/configs/root`. snapper's hourly timeline is turned off (`TIMELINE_CREATE="no"`) and a snapshot is made only once a day, so that the boot menu and the disk do not fill up with snapshots.

A snapshot contains only `@`. The home folder, logs, package cache, and Docker data (including the Delay Engine virtual disk) are separate subvolumes, so they are not included and do not change when you roll back. A snapshot takes no space at first, and afterwards occupies only as much as the system has changed.

### Rolling back

```bash
delay-snapshot list                 # list
sudo delay-snapshot rollback 12     # to state 12. Takes effect after restart
```

How it works: snapshot 12 is copied to a new writable subvolume (`@.new`), the current `@` is renamed to `@old-<time>`, and then `@.new` is renamed to `@`. GRUB and fstab find the system by name (`subvol=@`), so nothing else needs to be fixed. Because `/boot` is inside `@`, the kernel and initramfs also return to that point in time and stay consistent with each other. On the next boot, `delay-snapshot-boot.service` deletes the old `@` that had been running and regenerates the boot menu.

The `snapper rollback` command is not used. That command works by changing the default subvolume, which has no effect in this layout that boots with `subvol=@`. For listing and cleanup you can use snapper directly, for example `snapper -c root list`.

Subvolumes nested inside `@` (systemd's `/var/lib/machines`, `/var/lib/portables`, etc.) are not included in snapshots, so they are moved into the new system when rolling back.

### Boot to a previous state (GRUB)

Press **Esc** when turning on the PC to get the boot menu; under "Boot to a previous state" (이전 상태로 부팅) the snapshots are listed by date (grub-btrfs, latest 12). Snapshots are read-only, so they are booted with a RAM overlay (`systemd.volatile=overlay`, the `sd-volatile` hook in the initramfs). Therefore:

- System settings you change and apps you install in that state disappear after a restart. Files in the home folder are saved as usual.
- When you log in, Settings › System › Recovery opens and a "Roll back to this state" (이 상태로 되돌리기) button appears. If it works well, confirm with that button (or `sudo delay-snapshot rollback <number>`).

The boot menu is hidden by default (`GRUB_TIMEOUT_STYLE=hidden`, 1 second). GRUB does not check keys when the timeout is 0, so 1 second is used. It is most reliable to press Esc several times starting right after power-on. The menu is also set to appear while Shift is held (`keystatus --shift`), but this works only when the firmware reports key state, and it does not work on many UEFI PCs. On PCs with another operating system installed (found by os-prober), the menu is shown for 3 seconds.


### Text in the boot menu

The boot menu is in Korean: "DelayOS", "DelayOS Advanced Options" (DelayOS 고급 옵션; per-kernel entries and fallback initramfs), "UEFI Firmware Settings" (UEFI 펌웨어 설정), "Boot to a previous state" (이전 상태로 부팅), "DelayOS Recovery" (DelayOS 복구).

- `/etc/grub.d/10_delayos` and `30_delayos-firmware` write the entries in place of the grub package's `10_linux` and `30_uefi-firmware` (the entry ids and kernel options are the same). The original files are not deleted; only their execute permission is removed. When grub is updated the permission comes back, so it is removed again every time `10_delayos` runs, and by the pacman hook `65-delay-grub-ko.hook`.
- The snapshot menu is patched by `/usr/lib/delayos/delay-grub-ko snapshots` from the file generated by grub-btrfs: column headings "Date / Description" (날짜 / 설명); for each snapshot, "Boot this state (kernel …)" (이 상태로 부팅 (커널 …)) comes first and "…, fallback initramfs" (…, 대체 initramfs) after it. Microcode entries from a vendor other than this PC's CPU are left out. It works by inserting one line into `41_snapshots-btrfs`, and when grub-btrfs is updated the same hook inserts it again.
- One line at the end of `/etc/default/grub` reads `LANG` from `/etc/locale.conf` so that GRUB's own help text (key descriptions) is also shown in Korean.
- Hangul can be drawn only with GRUB's graphical terminal and a unicode font. If the font cannot be loaded (`$lang` is empty), the same entries appear with English titles ("DelayOS advanced options", "UEFI firmware settings", "DelayOS Recovery"). Only the "Boot to a previous state" submenu stays in Korean even in that case.
- "DelayOS Recovery" in the firmware boot menu and the help text of the dedicated bootloader `recovery.efi` are in English. Firmware and a GRUB image without a font cannot draw Hangul.
### Turning it on/off

It is on after a fresh install (the last step of `delay-postinstall`, `delay-snapshot setup --install-time`). On a PC installed from an older ISO, use "Turn on" (켜기) in Settings › System › Recovery, or:

```bash
sudo pacman -S --needed snapper snap-pac grub-btrfs inotify-tools
sudo delay-snapshot setup && sudo mkinitcpio -P && sudo grub-mkconfig -o /boot/grub/grub.cfg
```

To turn it off, run `sudo systemctl disable --now snapper-cleanup.timer delay-snapshot-daily.timer grub-btrfsd` and `sudo pacman -R snap-pac`.

## 2. DelayOS Recovery (recovery environment)

A small Linux (kernel + initramfs + squashfs, about 380 MB) that lives in the hidden disk partition `DELAYOS-RE`. It starts on its own even when the installed DelayOS does not start at all. It is used with the keyboard only, without network or GPU drivers, on the screen the firmware provides (`nomodeset`). Hangul is drawn by kmscon with its built-in font (GNU Unifont). If kmscon cannot open the screen, the same menu is shown in English. The menu is Korean when the installed system's language (`/etc/locale.conf`) is Korean and English otherwise; with an encrypted system partition it uses the language the boot entry was written with (`delayos.re.lang=`).

### How to enter

1. **Settings › System › Recovery › Advanced startup options › Restart now** (`sudo delay-recovery-ctl reboot`). The "Reset this PC" (이 PC 초기화) button opens the reset screen directly.
2. **Boot menu**: press Esc when turning on the PC → "DelayOS Recovery".
3. **Automatic**: if DelayOS fails to start normally 3 times in a row, the recovery environment opens on the fourth and offers startup repair.
4. **Firmware boot menu** (F8/F11/F12, etc.; UEFI only): "DelayOS Recovery". This is the route for when `/boot` or the GRUB files are broken and option 2 does not work. `EFI/DelayOS/recovery.efi` on the EFI partition is a standalone GRUB image that uses no file from `/boot`. If DelayOS's bootloader files disappear, the firmware moves on to this, the next entry in the boot order.

### Menu

| Item | What it does |
|---|---|
| Startup repair | Checks that the file system opens (asks whether to reset the log tree if it does not), checks the disk error log, optionally runs `btrfs check --readonly`, then `delay-deploy boot`: checks fstab, restores the kernel image, reinstalls GRUB, regenerates initramfs and grub.cfg, and tidies the UEFI boot order |
| System file check and repair | Finds missing or changed system files and reinstalls the packages. Apps, settings, and personal files are left as they are ([below](#system-file-check-and-repair)) |
| Roll back to a previous state | Pick from the snapshot list and run `delay-snapshot rollback` |
| Reset this PC | **Keep my files** or **Remove everything** (below) |
| Command prompt | A root shell. `delay-deploy`, `delay-snapshot`, btrfs-progs, cryptsetup, grub, efibootmgr, parted, and nano are available |
| Reboot to firmware settings (UEFI) | `systemctl reboot --firmware-setup` |
| Continue | Restart into DelayOS |

`btrfs check --repair` is not in the menu. It can make the state worse, so if needed you must judge and run it yourself from the command prompt.

The recovery environment handles only the DelayOS on the disk it was started from. NTFS, BitLocker, FAT partitions, the hidden Windows partitions (`DelayOS-Windows`, `DelayOS-WinSetup`), and other disks are not put in the target list. If the disk is encrypted (LUKS), it asks for the passphrase first and opens it with `cryptsetup open`. The work log is kept on the recovery partition in `delayos-re/logs/recovery-<date>.log` (latest 20).

Ctrl+Alt+F2 has a separate root shell.

### System file check and repair

This corresponds to Windows' `sfc /scannow` + `DISM /RestoreHealth`. When system files are missing or broken, it reinstalls only the system packages **and leaves apps, settings, and personal files alone**. Item 2 of the recovery environment menu and **Settings › System › Tools › "System file check" (시스템 파일 검사) / "Repair corrupted system files" (손상된 시스템 파일 복구)** use the same tool, `delay-sysfiles` (`/usr/share/delayos/apps/common/delay-sysfiles`, copied to `/usr/local/bin/delay-sysfiles` in the recovery environment).

```bash
sudo delay-sys-helper tools-verify     # check only (changes nothing)
sudo delay-sys-helper tools-repair     # repair according to the check result (uses a check result from within the previous hour if there is one)
delay-sysfiles check|repair --root /mnt/delayos   # recovery environment: inside the mounted system (chroot)
```

**Check** (3 stages, progress is printed line by line)

1. Package database (`/var/lib/pacman/local`): whether each entry has `desc` and `files`, and whether the name and version match the folder name.
2. Signing keyring: whether `/etc/pacman.d/gnupg` is readable, and whether all keys of the installed keyring packages (`/usr/share/pacman/keyrings`) are present.
3. Files: `pacman -Qkk` is split by the number of CPUs (up to 8) and run concurrently. Missing files, files with a different size, files with different content (SHA-256), and files of a different type count as corrupted. A file flagged for several reasons is counted only once.

**What is not counted as corrupted** (left as it is, and not touched by repair)

- Files that differ only in modification time, permissions, or owner.
- Changed files in `/etc`: those pacman marks as backup files (`backup`) are handled by pacman itself, and those it does not mark (for example `/etc/grub.d/41_snapshots-btrfs`) are only reported as "changed settings". A file **missing** from `/etc` is corrupted.
- Anything under `/var`, `/home`, `/root`, `/run`, `/tmp` (data that changes while running).
- Files that `NoExtract` in `pacman.conf` prevents from being installed (DelayOS does not install man, doc, info, or other languages). Exceptions made with `!` (Korean, English) are checked.
- Files that DelayOS's pacman hooks change on purpose: `/usr/lib/os-release`, the lock screen `LockScreen.qml`, `wine.inf`, `plugins.dat`, `__pycache__/*.pyc`. When the package is reinstalled, the hook makes the same change again.
- Add your own: one path (glob) per line in `/etc/delayos/sysfiles.ignore`.

**Repair** (`tools-repair`; in the recovery environment the menu shows the list and asks first)

1. Pre-repair snapshot: in the installed environment `delay-snapshot create` ("State before system file repair", 시스템 파일 복구 전 상태); in the recovery environment the menu creates it with `delay-snapshot --top` (btrfs). If a snapshot cannot be made, the recovery environment asks whether to continue. To undo, use "Roll back to a previous state".
2. If the signing keyring is wrong, it is rebuilt (`pacman-key --populate`; if unreadable, a fresh `--init`; if that fails, the old keyring is restored).
3. If a package database entry is broken, it is recreated with `pacman -U --dbonly` from that package's file (cache or network). The install reason (explicit/dependency) is kept if it can be read from the old `desc`. A broken entry is not deleted but moved to `/var/lib/pacman/local.corrupt-<time>/`. If the file is nowhere to be found, it only tells you.
4. Find the package file of the **exact installed version**. ① The system's package cache (`/var/cache/pacman/pkg`; in the recovery environment the `@cache` subvolume is mounted at `/var/cache`). ② Failing that, the network: only the repository lists are fetched into a temporary `--dbpath` (the real sync DB is not touched, so no partial update occurs), and if the version is the same it is downloaded into the cache with `pacman -Sw`; if the repository has only a newer version, the same version is fetched from the Arch Linux Archive, for official repository (core/extra/multilib) packages only. DelayOS repository packages work only when the same version exists. ③ If neither works, a Korean message (connect to the internet and run again; if that does not work, restore a snapshot or "Reset this PC (keep my files)").
5. Install everything at once with `pacman -U --noconfirm --overwrite <only the corrupted files>`, and if that fails, retry one by one. `--overwrite` is given only the file paths found to be corrupted (`'*'` is not used).
6. **Changed settings in /etc are preserved**: for pacman backup files, reinstalling the same version leaves the user's file untouched, and if the version differs the new default is placed beside it as `.pacnew`. Changed `/etc` files without a backup mark are copied aside before installation and restored afterwards.
7. The repaired packages are checked again to confirm.
8. If kernel/boot packages (`linux*`, `mkinitcpio*`, `grub*`, `*-ucode`, `systemd`, `glibc`, `filesystem`, etc.) or `/boot`, `/usr/lib/modules`, `/usr/lib/initcpio` were repaired, initramfs and the GRUB configuration are regenerated. The recovery environment uses the same `delay-deploy --force boot` as startup repair; the installed environment uses `mkinitcpio -P` (skipped if a hook already did it during package installation) and `grub-mkconfig`.
9. Logging: in the recovery environment all output is kept in `delayos-re/logs/recovery-<date>.log`. At the end it shows the result and asks whether to restart. In the installed environment the output appears line by line in the Settings app's output card, and the result (`/run/delay-sysfiles/last`) is read by the Tools page and used for the "Last check" (마지막 검사) line and the state of the "Repair" (복구) button.

**Network (recovery environment)**: the recovery environment has no network. Only when a package is not in the cache is `systemd-networkd` started, at that moment, to connect wired Ethernet by DHCP (`systemd-networkd` and `systemd-resolved` are part of systemd, so no package was added to the recovery environment. What was added to the image is one script, about 34 KB). Wireless does not work (no firmware and no `iw`). If DHCP provides no DNS, 1.1.1.1 and 9.9.9.9 are used as a last resort. If the connection fails, only packages in the cache are repaired and the rest is reported as in item 3 above.

**Limits**: it looks only at files of packages (files pacman does not know about, settings, and files in the home folder are not covered). A package whose files you edited yourself (files under `/usr` that the user changed on purpose) shows up as corrupted, and repair restores it to the original. This is not irreversible (snapshot), but if the change was intended, add it to `/etc/delayos/sysfiles.ignore`. The time a check takes depends on the number of packages and the disk speed (see the measurements below).

**What was tested** (VMware headless VM, an installed DelayOS (installed with `delay-deploy apply`, btrfs, 1404 packages, 4 CPUs, SATA SSD): three system files were deliberately broken (a tool deleted, a `.so` truncated, a `/usr/share` file edited) while `/etc/nanorc` and `/etc/grub.d/41_snapshots-btrfs` had been modified

| Test | Result |
|---|---|
| `tools-verify` | Found exactly those 3 packages, 0 false positives |
| `tools-repair` cache / network | Both restored; `/etc` changes intact down to the hash; pre/post-repair snapshots created |
| Deleting `files` of a package DB entry, deleting a signing key, a leftover `db.lck` | The check found them, and repair revived the entry from the package file in the cache, re-added the key, and removed the lock |
| Deleting the `grub-btrfs` files | initramfs and grub.cfg regenerated after repair |
| No network + no cache | Reported the packages it could not repair with a Korean message; the system was not changed |
| Recovery environment (booting the real `DELAYOS-RE` partition, menu item 2) | Check 23 s, exactly 3, repair after confirmation, `/etc` changes kept, snapshot created, 0 found by the check after restart |

Check time (1404 packages): the check in Settings › Tools took **about 40 s (disk cache dropped)** and 31 s (cache warm). On the same system a single `pacman -Qkk` process took 62 s (dropped) / 28 s (warm); `pacman -Qk`, which checks only existence, took 6.6 s but cannot find truncated or changed files, so it is not used. 23 s in the recovery environment.

### Reset this PC

The source is the read-only snapshot `@factory` taken at the very last moment of installation (Calamares module `delayos_factory`). A reset creates a new `@` from `@factory`, so it finishes in a few seconds and downloads nothing.

**Keep my files** (`delay-snapshot reset keep`)

- Apps, drivers, and system settings added after installation are lost.
- Kept: the entire home folder, user accounts and passwords (`/etc/passwd`, `shadow`, `group`, etc.), the PC name, Wi-Fi settings, Bluetooth pairings, the hidden Windows configuration (`/etc/delayos`), fstab.
- The previous state remains as a "State before reset" snapshot.
- The system returns to the version it had at installation, so you must run updates after the reset.

**Remove everything** (`delay-snapshot reset wipe`)

- `@home`, `@cache`, `@log`, `@docker` and all snapshots are deleted and recreated. Accounts are deleted too.
- The menu asks for a new account name and password and creates it. The groups are the same as the installer gave the first account.
- It asks for confirmation twice. It cannot be undone.
- The disk is not overwritten. If you need to erase a PC unrecoverably before handing it to someone else, reinstall the whole disk from the install USB (on an SSD, TRIM clears the erased blocks).

If `@factory` does not exist (installed from an older ISO, or deleted), a reset is not possible and it points you to the install USB. To make the current state the source, run `sudo delay-snapshot factory --refresh`.

`@factory` takes more disk space the more the system diverges through updates (with long use, roughly the size of the system, around 10 GB). If space matters more, you can delete it with `sudo btrfs subvolume delete`, but you will no longer be able to reset.

### Boot failure detection

`/boot` is on btrfs, so GRUB cannot write to `/boot/grub/grubenv`. Therefore the state is kept in **`delayos-re/grubenv` on the recovery partition (ext4)**.

- GRUB (code generated by `/etc/grub.d/45_delayos-recovery`): at every boot it writes `delay_boot_ok=0`, and raises `delay_boot_tries` if the previous boot did not set it to `1`. When it reaches 3, it selects "DelayOS Recovery" and clears the counter.
- DelayOS: writes `delay_boot_ok=1` when the login screen is up 90 seconds after boot (`delay-boot-ok.timer`), and on a normal shutdown/restart (`delay-boot-ok.service`).
- Go to the recovery environment just once: `delay_next=recovery`, `delay_re_action=<action>`. GRUB reads and clears them.

Forcing the power off three times in a row within 90 seconds opens the recovery environment. Just choose "Continue". Check the state with `sudo delay-recovery-ctl status`.

### Recovery partition

- The Calamares module `delayos_recoverypart` creates it after `partition` and before `delayos_winparts` and `mount` (if hidden Windows is installed together, the temporary setup partition sits right after the system partition, and after the Windows installation finishes that 10 GB goes back to the system partition). It takes 2 GiB from the end of the freshly created, empty system partition, formats it as ext4 (`DELAYOS-RE`), and copies in the recovery environment from `/usr/share/delayos/recovery/image` (on the live system this path is a link to `/delayos/recovery` on the install USB). The actual work is `delay-deploy recovery create`.
- Cases where it is not created (installation continues): disk smaller than 64 GB, system not btrfs, LVM/RAID, an MBR disk with no free primary partition slot, an ISO built without the recovery environment.
- On GPT it gets the partition name `DELAYOS-RE` and the "required partition" attribute. The udev rule `62-delayos-recovery.rules` (`UDISKS_IGNORE`) keeps it out of the file manager.
- To create or repair it later: Settings › System › Recovery › "Create/Update" (만들기/업데이트) for the recovery partition, or

```bash
sudo delay-deploy recovery create /     # if absent: creates it by shrinking the system partition by 2 GiB while running
sudo delay-deploy recovery install      # if present: only copies the recovery environment again
sudo delay-deploy boot /                # also redo the boot menu entries and the dedicated bootloader
```

On installs that use Secure Boot (`delayos-sb-general`, docs/en/secure-boot.md), the recovery environment's kernel is replaced with a signed copy (when it is the same kernel image). The dedicated bootloader `recovery.efi` is unsigned, so it is not installed in that configuration.

## 3. delay-deploy

```
delay-deploy boot <root> [--esp <path>] [--bios <disk>]            bootloader and boot entries (bcdboot)
delay-deploy apply <image> <partition> [--format|--replace-system]  unpack an image (dism /apply-image)
delay-deploy capture <root> <image>                                 create an image (dism /capture-image)
delay-deploy recovery status|create|install|loader                  recovery partition (reagentc)
common: --dry-run (print what would be done without changing anything), --force, --help
```

### boot

`<root>` is where DelayOS is mounted. `/` means the running system; in the recovery environment or on the install USB it is somewhere like `/mnt`. Other file systems (`/proc`, `/dev`, the EFI partition) are mounted and unmounted by the tool itself.

1. fstab check: if the UUID of the root or EFI partition differs from the real one, it is corrected, and other entries pointing to nonexistent devices get `nofail` (the original is saved as `fstab.delay-bak`). If there is no root entry at all, a new one is written.
2. If `/boot/vmlinuz-*` is missing, it is restored from the copy the kernel package put in `/usr/lib/modules/<version>/vmlinuz`.
3. `grub-install`: on UEFI, `EFI/DelayOS` and the firmware entry "DelayOS", the fallback path `EFI/BOOT/BOOTX64.EFI` (not overwritten if it belongs to another operating system), and the recovery-only `recovery.efi`. On BIOS, the disk's MBR. In a Secure Boot configuration, the signed GRUB and kernel are put back with `delay-winsetup sb-setup`.
4. `mkinitcpio -P`
5. `grub-mkconfig`
6. Move DelayOS to the front of the UEFI boot order.

### apply / capture

```bash
sudo delay-deploy capture / /mnt/usb/delayos.dimg            # capture the running system (@ only)
sudo delay-deploy apply /mnt/usb/delayos.dimg /dev/sdb2 --esp /dev/sdb1 --format
sudo delay-deploy apply delayos.dimg /dev/nvme0n1p2 --replace-system   # replace only @, keep @home
```

- `.dimg` is a `btrfs send` stream of a read-only snapshot compressed with zstd. `.tar.zst` and `.sfs` also work (chosen by extension).
- `apply` creates the subvolumes `@ @home @cache @log @snapshots @docker` and fstab, and runs `boot`. User accounts are exactly as they are in the image.
- When booted from the install USB, the USB's `airootfs.sfs` can also be applied. In that case the kernel is copied from the USB and `delay-postinstall` is run. You have to create the account yourself. This is a way to install without the installer, and the VM used to test the features in this document was installed this way too.
- `--overlay <folder>`: after unpacking the image, overwrite with the files in the folder.

### Safeguards

- It does not unpack an image onto NTFS/BitLocker/FAT/exFAT, the EFI partition, `DELAYOS-RE`, or the hidden Windows partitions, even with `--force`.
- It refuses mounted partitions and partitions used by the running system.
- Another partition on the same disk as the running system, or the MBR of another disk, needs `--force`. The recovery environment starts from the recovery partition on the same disk, so the menu calls it with `--force`.
- A partition that has a file system is erased only with `--format`. If DelayOS is already there, you must choose either `--format` or `--replace-system`.

## Build

`build.sh` calls `recovery/build-recovery.sh` to build the recovery environment. `recovery/profile` is a small archiso profile, and in mkarchiso's netboot mode it produces only the kernel, initramfs, and `airootfs.sfs` (no ISO). The kernel is the same `linux-delayos` package as in the main ISO. The result is placed in `/delayos/recovery/delayos-re/` on the ISO. It is next to the live image (`airootfs.sfs`) rather than inside it to keep the image under 4 GiB (see "A single file must be under 4 GiB" in [secure-boot.md](secure-boot.md)). On the live system `/usr/share/delayos/recovery/image` is a link to that folder, and the installer copies the files into the same path on the installed system (`/usr/lib/delayos/delay-medium stage`), so the recovery partition can be recreated later.

- If the sources (`recovery/`, the three tools) and the kernel package are unchanged, it is not rebuilt. A fresh build takes 3 to 5 minutes.
- `DELAYOS_RECOVERY=0 ./build.sh`: build without the recovery environment. `DELAYOS_RE_REBUILD=1`: force a rebuild.
- To try building it separately: `sudo RE_KERNEL=linux-lts recovery/build-recovery.sh /tmp/re-image` (with a kernel from the Arch repositories, without a local repository).
- `delay-deploy`, `delay-snapshot`, and `delay-recovery-ctl` are copied in from `profile/airootfs/usr/local/bin`. Only the recovery menu `delay-recovery` is in `recovery/profile`.
- `delay-sysfiles` is copied from `profile/airootfs/usr/share/delayos/apps/common/delay-sysfiles` (the same file as on the installed system) to `/usr/local/bin/delay-sysfiles` in the recovery environment. The recovery environment package list (`recovery/profile/packages.x86_64`) already has `pacman` and `gnupg` through `base`, so no package was added (only noted down).

## Files

| Path | Contents |
|---|---|
| `/usr/local/bin/delay-snapshot` | Snapshot create/list/delete/rollback, `setup`, `factory`, `reset` |
| `/usr/local/bin/delay-deploy` | boot / apply / capture / recovery |
| `/usr/local/bin/delay-recovery-ctl` | Restart into the recovery environment, record boot success, status |
| `/usr/share/delayos/apps/common/delay-sysfiles` | System file check and repair (`check`, `repair`, `status`). In the recovery environment: `/usr/local/bin/delay-sysfiles` |
| `/usr/lib/delayos/delay-sys-helper` `tools-verify`, `tools-repair`, `org.delayos.syshelper.policy` | "System file check" and "Repair corrupted system files" in Settings › System › Tools (password required) |
| `/run/delay-sysfiles/` | Last check result (`last`, `damaged.tsv`, `pkgs`, `etc-modified`, `db-bad`) |
| `/etc/delayos/sysfiles.ignore` | Files to exclude from the check (glob, one per line). You create it yourself |
| `/etc/grub.d/45_delayos-recovery` | Boot menu entry "DelayOS Recovery", one-time start, detection of 3 failures |
| `/etc/grub.d/10_delayos`, `30_delayos-firmware`, `/usr/lib/delayos/delay-grub-ko`, `/etc/pacman.d/hooks/65-delay-grub-ko.hook` | Korean boot menu |
| `/usr/lib/systemd/system/delay-snapshot-{daily.timer,daily.service,boot.service}` | Daily snapshot, cleanup after a rollback |
| `/usr/lib/systemd/system/delay-boot-ok{.service,.timer,-mark.service}` | Recording boot success |
| `/usr/lib/udev/rules.d/62-delayos-recovery.rules` | Hiding the recovery partition |
| `/usr/lib/delayos/delay-recovery-info`, `org.delayos.recovery.policy` | Channel through which the Settings app reads the state without a password (changes go through `delay-sys-helper recovery …`, password required) |
| `/usr/share/delayos/apps/settings/{sb/recovery.py,qml/pages/Recovery.qml}` | Settings › System › Recovery |
| `/etc/xdg/autostart/org.delayos.Session.desktop` | Open the recovery page when booted from a snapshot |
| `/usr/lib/calamares/modules/delayos_recoverypart`, `delayos_factory` | Installer steps |
| `recovery/profile`, `recovery/build-recovery.sh` | The recovery environment's archiso profile and build script |
| `/etc/snapper/configs/root`, `/etc/mkinitcpio.conf.d/delayos-snapshots.conf` | Written by `delay-snapshot setup` |

What changed in the installer configuration: two lines in `btrfsSubvolumes` of `mount.conf`, `/.snapshots → @snapshots` and `/var/lib/docker → @docker`, and in the execution order of `settings.conf`, `delayos_recoverypart` (after `partition`, before `delayos_winparts`) and `delayos_factory` (right before `umount`).

## Limits

- The recovery environment's kernel is the one from when the ISO was built. Updating the system does not change the recovery partition (distributing the recovery environment as a package does not exist yet).
- On PCs that boot in BIOS (legacy) mode there is no dedicated bootloader, so if GRUB cannot read `/boot` you cannot enter the recovery environment. Use the install USB.
- On an encrypted (LUKS) install, the boot menu appears only after GRUB first asks for the passphrase. "DelayOS Recovery" in the firmware boot menu starts without a passphrase, and the recovery environment asks for it.
- Startup repair uses the GRUB and mkinitcpio inside the installed system. If the system is so broken that they are gone, use rollback or reset.
- While booted from a snapshot, `delay-deploy boot /` cannot be used (the root is a RAM overlay).
