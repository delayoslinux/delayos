# DelayOS Setup Helper (`DelayOS-Setup.exe` for Windows)

An app you run on Windows that installs DelayOS next to Windows **in just a few clicks**. It can also create an install USB disk and download the ISO.
The source is in [`windows-setup/`](../../windows-setup); the automatic install on the install-USB side is `profile/airootfs/usr/local/bin/delay-autoinstall`.

## For users

### What it does

1. **Start**: "Install DelayOS on this PC" / "Create a USB install disk" / "Only download the ISO file" (Korean UI strings: "이 PC에 DelayOS 설치" / "USB 설치 디스크 만들기" / "ISO 파일만 내려받기")
2. **Install type**: Full (recommended) or Minimal. The result is the same as choosing it in the installer on the install USB (`DELAYOS_SOFTWARE=minimal`).
3. **Install location**
   - **Next to Windows**: A slider sets the size of DelayOS. The minimum is 20 GB (15 GB for a minimal install) and the default is 80 GB (40 GB for a minimal install).
     The maximum is what Windows allows (`Get-PartitionSupportedSize`) − 1 GB, limited so that at least 20 GB or 10 % of the size of C: stays free on C:.
   - **Another drive**: Free (unallocated) space on a disk that has no Windows, or an uninitialized empty disk. Disks that contain Windows, USB devices,
     MBR disks, and disks with Windows partitions (including recovery partitions) are listed but cannot be selected. **Existing partitions are not erased.**
4. **Confirm**: Shows the list of things it will do, in order. It includes BitLocker, Fast Startup, and Secure Boot notices and a "I have made a backup" confirmation.
5. **Prepare**: Download the ISO (resumable, sha256 check) → shrink C: → create the install-files partition → copy and verify files → boot entry.
6. **Restart**: Everything after that proceeds on its own. On the install screen you choose a user name and password; when it finishes, the PC restarts into DelayOS and the Welcome app opens.

It takes about 20 to 40 minutes (most of it is the copy and app installation after the restart).

### SmartScreen warning

`DelayOS-Setup.exe` is not code-signed yet. The first time you run it, a "Windows protected your PC" window (Korean: "Windows의 PC 보호") appears:
click **More info → Run anyway** (Korean: 추가 정보 → 실행). To check that the file is the official release, compare it with the `DelayOS-Setup.exe.sha256` published alongside it
(PowerShell: `Get-FileHash .\DelayOS-Setup.exe`). A window asking for administrator rights (UAC) also appears, because the app changes partitions and boot entries.

### BitLocker

If BitLocker is on for C: (detected via WMI `Win32_EncryptableVolume`, or `manage-bde -status` if that is not available), you choose what to do on the confirmation screen.

- **Suspend (default, recommended)**: `manage-bde -protectors -disable C: -RebootCount 3`. Protection turns back on by itself after Windows has started three times.
  The disk stays encrypted. DelayOS does not read or write C:.
- If you do not want to suspend it, use **Show recovery key** to view the 48-digit recovery key, write it down, and tick "I have written it down"; only then can you continue.
  The recovery key is not saved to the log file.

### Fast Startup

If Windows "Fast Startup" is on, we recommend turning it off (checked by default). Turning it off sets `HiberbootEnabled=0`; Undo restores the original value.

### Secure Boot

You do not need to turn it off. The PC starts with the ISO's signed shim and GRUB ([secure-boot.md](secure-boot.md)).
If this is the first time on that PC, a blue screen appears once right after the restart:
**Enter → any key → Enroll key from disk → DELAYSETUP → `delayos-general-ca.cer` → Continue → Yes → Reboot.**
On a PC with Secure Boot on, the "DelayOS Setup" entry is placed first in the boot order so that the install continues after this restart (it is removed from the DelayOS side when the install finishes or fails).

### If Windows opened again before the install

When you log in, the setup helper opens on its own (Task Scheduler task `DelayOS-Setup`, at logon, with administrator rights). It shows the report left by the install-USB side (`delayos-autoinstall-result.txt`)
and lets you choose **Restart and install** (the same one-time boot entry) or **Undo everything**.
If the PC skips that entry and starts Windows directly, pick **DelayOS Setup** in the firmware boot menu (F12/F11/F8/Esc).

### Removal (deleting DelayOS and giving the space back to Windows)

This is not done automatically. Deleting partitions cannot be undone, so you do it yourself in Disk Management after checking sizes and positions.
The setup helper's first screen has the same instructions under "To remove DelayOS and return the space to Windows" (Korean: "DelayOS를 지우고 공간을 Windows로 되돌리려면").

1. Move the files you need from DelayOS to a USB drive or the cloud (Windows cannot read DelayOS's btrfs).
2. `diskmgmt.msc` → **Delete Volume** on the DelayOS partition **right after** C: (no file system shown) and, if present, the 2 GB recovery partition after it (DELAYOS-RE).
   If you installed with the setup helper, `EFI\DelayOS\installed-by-setup.txt` on the EFI partition holds the PARTUUID of the DelayOS partition
   (compare with `Get-Partition | Select DiskNumber,PartitionNumber,Guid,Size`).
3. C: → **Extend Volume** to merge the free space back.
4. Administrator command prompt: `mountvol S: /s` → `rmdir /s /q S:\EFI\DelayOS` → `mountvol S: /d`
5. In `bcdedit /enum firmware`, take the `{GUID}` of the entries whose description is `DelayOS` or `DelayOS Recovery` and run `bcdedit /delete {GUID}`.

The Windows boot manager does not go through DelayOS, so this procedure does not change how Windows starts.
If you installed on "Another drive", you only need to delete the DelayOS partition on that disk (and the EFI partition the setup helper created).

### Log

Every action is recorded in `%ProgramData%\DelayOS-Setup\log.txt` (commands run, output, exit codes).
The same folder holds `state.json` (the action record used for undoing) and `bcd-backup-*` (a full copy of the boot configuration from before the change, restorable with `bcdedit /import`).
The install-USB side's log is `/var/log/delay-autoinstall.log` on the installed DelayOS (on failure, `delayos-autoinstall-result.txt` on DELAYSETUP and `/run/delay-autoinstall/log.txt`).

## How it works

```
Windows (DelayOS-Setup.exe, administrator)              Restart                    Install USB image (boots from DELAYSETUP)
──────────────────────────────────────                 ─────────                    ─────────────────────────────────────────
Probe: Get-Disk/Get-Partition,                                                       firmware BootNext ─► shim ─► signed GRUB
       Get-PartitionSupportedSize, ESP,                                              ─► EFI\DelayOS\grub.cfg (delay.autoinstall=1 …)
       BitLocker(WMI+manage-bde), Fast Startup,                                      ─► archiso live system (copytoram=n)
       UEFI/Secure Boot                                                              delay-autoinstall.service  (root, checks and install)
Planner (pure functions, unit tests)                                                 delay-autoinstall-ui      (full screen, account input)
ISO download + sha256                                                                  └ delay-deploy apply airootfs.sfs (existing tool)
Resize-Partition C:  ─┐                                                                  └ delay-postinstall (DELAYOS_SOFTWARE)
New-Partition DELAYSETUP (FAT32) ─┤ recorded in state.json at each step                └ locale/time zone/account, delay-winsetup sb-install,
ISO file copy + airootfs.sha512 check                                                      delay-snapshot factory, schedule first-boot cleanup
grub.cfg patch + delayos-autoinstall.conf                                            ─► restart ─► DelayOS
bcdedit /copy {bootmgr} → path \EFI\BOOT\BOOTX64.EFI                                     delay-autoinstall-finalize.service:
       → {fwbootmgr} displayorder, bootsequence                                         delete DELAYSETUP, grow DelayOS partition and btrfs,
schtasks DelayOS-Setup (if Windows opens first)                                         recovery partition (delay-deploy recovery create)
```

Disk layout ("Next to Windows"). It uses only the space freed by shrinking C:. The Windows recovery partition after C: stays untouched.

```
Before install:   | EFI | MSR | C: ................................................ | WinRE |
After prepare:    | EFI | MSR | C: .................... | (free space: DelayOS) | DELAYSETUP | WinRE |
After install:    | EFI | MSR | C: .................... | DelayOS (btrfs)    | DELAYSETUP | WinRE |
After first boot: | EFI | MSR | C: .................... | DelayOS ........................| DELAYOS-RE | WinRE |
```

### Windows side (`windows-setup/`)

| File | Contents |
|---|---|
| `DelayOS.Setup/Core/Planner.cs` | Size calculation, disk selection, layout invariants (`Validate`). No Windows API → unit-tested |
| `DelayOS.Setup/Core/BootFiles.cs` | Kernel arguments, `grub.cfg`/systemd-boot entry patching, plan file format, checksum file reading |
| `DelayOS.Setup/Platform/Probe.cs` | PC information (PowerShell storage cmdlets → JSON) |
| `DelayOS.Setup/Platform/Preparer.cs` | Preparation steps and undo. Each step is first written to the `Journal` (`state.json`) |
| `DelayOS.Setup/Platform/Downloader.cs` | HTTP Range resume (`*.part`), sha256 |
| `DelayOS.Setup/Platform/UsbWriter.cs` | Writing the image to USB (volume lock/dismount, write, read back and compare sha256) |
| `DelayOS.Setup/UI/*` | WPF wizard (screens built in code, rounded glass style, accent color #4D6BFE) |
| `DelayOS.Setup.Tests/` | Planning logic tests (no package dependencies, offline) |

What the preparation step guarantees:

- The only existing partition it changes is **C:**, and the only method is Windows' `Resize-Partition`. Right before that it asks `Get-PartitionSupportedSize` again
  and checks that the position and size of C: are the same as when the plan was made. Other partitions are only read.
- It checks that each new partition matches the planned offset and size exactly, and when undoing it deletes only partitions with **a GUID this app created + the same position and size**.
- On failure or cancellation it undoes the recorded steps in reverse: scheduled task → one-time boot → boot entry → Fast Startup → BitLocker → DELAYSETUP → C: size.
  If something could not be undone, it names it and shows where the log file is. Even if the app crashes, `state.json` remains so the next run can undo it.
- The boot entry is a firmware entry created with `bcdedit /copy {bootmgr}`. It does not change the Windows boot manager itself (`{bootmgr}`) or the existing order (only on PCs with Secure Boot on, the new entry goes first),
  and it backs up everything with `bcdedit /export` before making changes. The Windows switch helper (`winboot/windows/agent.ps1`) uses the same method.
- Only when a disk in "Another drive" is uninitialized (RAW) does it run `Initialize-Disk -PartitionStyle GPT`, and then it re-plans from the actual partition table afterward.
- USB creation shows only devices with BusType USB/SD/MMC, no Windows on them, and 2 TB or smaller, and right before writing it checks again that it is the same device (UniqueId, size).

### Install-USB side (`delay-autoinstall`)

Kernel arguments: `delay.autoinstall=1 delay.autoinstall.mode=full|minimal delay.autoinstall.target=beside-windows|other-disk delay.autoinstall.lang=ko_KR.UTF-8 systemd.wants=delay-autoinstall.service`
(the setup helper appends them to the end of the `linux` line that starts the live system in `EFI\DelayOS\grub.cfg` on DELAYSETUP).

Plan file `DELAYSETUP:\delayos-autoinstall.conf` (KEY=VALUE, ASCII):

| Key | Meaning |
|---|---|
| `DELAYOS_AUTOINSTALL` | `1` |
| `MODE`, `TARGET` | Must match the kernel arguments |
| `STAGING_PARTUUID`, `STAGING_OFFSET`, `STAGING_SIZE` | The DELAYSETUP partition (GPT partition GUID, bytes) |
| `DISK_GUID`, `DISK_SIZE` | The GPT GUID of the disk |
| `ROOT_START`, `ROOT_END`, `ROOT_MIN_BYTES` | Free space to give DelayOS (bytes). `ROOT_END` = `STAGING_OFFSET` |
| `LANG`, `TIMEZONE`, `HOSTNAME` | `ko_KR.UTF-8`, `Asia/Seoul`, `delayos-pc` (same as the Calamares settings) |

Cases where `delay-autoinstall run` **refuses without writing anything** (it shows a Korean error on screen and leaves a result file on DELAYSETUP):
not UEFI / the volume it booted from is not the plan's PARTUUID, label `DELAYSETUP`, and FAT / the disk is not GPT or its GUID differs /
the position of DELAYSETUP differs from the plan / the **free space right before DELAYSETUP** does not end at `ROOT_END`, starts more than 1 MiB later than `ROOT_START`, or
is smaller than the minimum size (20 GB for Full, 15 GB for Minimal) / it is a next-to-Windows install but that disk has no EFI partition or has less than 24 MB free.
In other words, the only place it installs is **the one free space the setup helper marked (right before DELAYSETUP)**.

Install order: (on another disk without an EFI partition, a 512 MB EFI partition) → a partition `DelayOS` over the whole free space → btrfs →
`DELAYOS_SOFTWARE=<mode> delay-deploy --force apply /run/archiso/bootmnt/arch/x86_64/airootfs.sfs <partition> --esp <EFI>`
(apply the live image + `delay-postinstall` + bootloader) → locale, time zone, PC name → account (the name entered on screen and a SHA-512 crypt password; groups are the same as in Calamares `users.conf`; `%wheel` sudo)
→ `delay-winsetup sb-install` (Secure Boot) → `delay-snapshot factory --refresh` (the copy used for resetting this PC) → `/etc/delayos/autoinstall.conf` and scheduling first-boot cleanup
→ delete the "DelayOS Setup" firmware entry → restart after 10 seconds. `--force` is needed because DELAYSETUP (the running medium) is on the same disk.
If it fails midway, it deletes the partitions it created, the new `EFI\DelayOS` on the EFI partition, and the new firmware entry, and removes "DelayOS Setup" from the boot order so the next start is Windows.

First boot (`delay-autoinstall finalize`): it deletes DELAYSETUP only when DELAYSETUP has the plan's PARTUUID, label, and plan file and is located **right after** the DelayOS partition,
then grows the DelayOS partition to that end, runs `btrfs filesystem resize max /`, followed by `delay-deploy recovery create /` (2 GB recovery partition) and `recovery loader`.
If any condition differs, it deletes nothing and only writes a log.

Integration points (nothing else is changed):

- `profile/airootfs/usr/local/bin/delay-deploy`: the `DELAYOS_SOFTWARE` passed to `delay-postinstall` now takes the caller's value (default `recommended`, one line).
- Enabling the service: it is not enabled in the image; the kernel argument `systemd.wants=delay-autoinstall.service` that the setup helper appends starts it for that one boot only (`build.sh` is unchanged). The service also has `ConditionKernelCommandLine=delay.autoinstall=1`.
- `packages/delayos-live-only.list`: new file list. The service file is run as `python3 …` so it does not need an executable bit (`profiledef.sh` is unchanged).
- New files: `usr/local/bin/delay-autoinstall`, `usr/lib/delayos/autoinstall/{delay-autoinstall-ui,autoinstall.qml}`,
  `etc/systemd/system/delay-autoinstall{,-finalize}.service`, `etc/xdg/autostart/org.delayos.AutoInstall.desktop`.

## Where to get the ISO

There is **no public ISO download URL yet** (only the `[delayos]` package repository is published, as the GitHub release `repo-delayos`; see [packaging.md](packaging.md)).
So the URL is a configuration value. The default is the following two files of the GitHub "latest release".

```
https://github.com/robiox-ui/delayos/releases/latest/download/delayos-x86_64.iso
https://github.com/robiox-ui/delayos/releases/latest/download/delayos-x86_64.iso.sha256
```

When making a release, just upload the `delayos-YYYY.MM.DD-x86_64.iso` and `.sha256` produced by `build.sh` under the names above
(if the checksum file has only one entry, its value is used even if the file name differs). To use another location, put
`DelayOS-Setup.json` next to the executable or in `%ProgramData%\DelayOS-Setup\` (https only):

```json
{ "IsoUrl": "https://example.org/delayos.iso", "Sha256Url": "https://example.org/delayos.iso.sha256", "AllowUnverifiedLocalIso": true }
```

Or `DelayOS-Setup.exe --iso-url URL --sha256-url URL`. You can also use an ISO you already have: it is compared with `<ISO name>.sha256` or `sha256sums.txt` in the same folder,
and if neither exists you must tick "I will use an unverified ISO" (the sha256 is written to the log). Before installing, it checks that the ISO contains the DelayOS live files, the UEFI boot configuration,
(on a PC with Secure Boot on) `delayos-general-ca.cer` and MokManager, and that no file is 4 GB or larger.

## Building

```powershell
powershell -ExecutionPolicy Bypass -File windows-setup\build.ps1                    # tests + self-contained exe (about 63 MB, no .NET install needed)
powershell -ExecutionPolicy Bypass -File windows-setup\build.ps1 -Variant small     # about 0.5 MB, needs the .NET 8 Desktop Runtime
powershell -ExecutionPolicy Bypass -File windows-setup\build.ps1 -Screenshots       # + demo screen PNGs
```

- The .NET 8 SDK is required (`windows-setup/global.json`). The script installs nothing. On the first build, NuGet downloads the .NET runtime pack.
- **Reproducible build**: `Deterministic`, `ContinuousIntegrationBuild`, `PathMap`, and `bin/obj` are deleted before every build. Two clean builds with the same SDK produced byte-identical exe files.
- Keep the output folder path short. Windows cannot run an exe located at a path longer than 260 characters (the WPF native DLLs fail to load and the process exits).
- CI: `.github/workflows/windows-setup.yml` (windows-latest, tests, exe, screens, artifacts).
- Screens only: `DelayOS-Setup.exe --demo` (a fictional PC, changes nothing), `--screenshots <folder>`.

### Code signing (later)

The repository contains no keys. After the build, `build.ps1` signs if one of the following is present:
`DELAYOS_SIGN_CERT_THUMBPRINT` (certificate store), `DELAYOS_SIGN_PFX` + `DELAYOS_SIGN_PFX_PASSWORD`, `DELAYOS_SIGN_COMMAND` (`{file}` is replaced by the exe path; Azure Trusted Signing, etc.),
`DELAYOS_SIGN_TIMESTAMP_URL` (default DigiCert). In CI, if you set the repository secrets `DELAYOS_SIGN_PFX_BASE64` and `DELAYOS_SIGN_PFX_PASSWORD`, they are written to a temporary file only for that job.
Unless it is an EV certificate, the warning may continue until SmartScreen reputation builds up.

## What was tested and what was not

- Planning logic: `DelayOS.Setup.Tests` (size calculation, disk selection, layout invariants, detecting a disk that changed after planning, patching the real `grub.cfg` of the 2026.11.30 ISO, plan file, checksum format, USB rules).
- Screens: every page was drawn with demo data using `--screenshots` and checked.
- Install-USB side (2026.11.30 ISO, VMware UEFI virtual machine, Secure Boot off, 2026-11-30): `windows-setup/linux-test/prepare-disk.sh`
  imitated the disk the setup helper leaves behind (ESP · MSR · NTFS "C:" 30 GB · 26 GB free space · DELAYSETUP 6 GB (ISO files, patched grub.cfg, plan file) · WinRE).
  - `region-checks.sh`: the real disk is OK (26.00 GiB); a wrong disk GUID, PARTUUID, DELAYSETUP position, a partition inside the free space, a grown C:, MBR, insufficient size, and a mismatched end position were all rejected.
  - With `efibootmgr`, a one-time boot entry pointing to `\EFI\BOOT\BOOTX64.EFI` on DELAYSETUP (not the EFI partition) → the firmware started from that partition, GRUB read the patched `grub.cfg`,
    the kernel arguments were passed through unchanged, and archiso mounted DELAYSETUP at `/run/archiso/bootmnt`.
  - In that live session, I ran `delay-autoinstall.service` (not in this ISO yet, so the file was added and started) and the progress screen → account entry (screen → sudo → `set-account`, SHA-512 hash)
    → `sda6` (DelayOS, 26 GB) was created only in the free space, the install took about 3 minutes, the "DelayOS Setup" entry was deleted, restart → login screen (Tester) → Welcome app.
    Language ko_KR.UTF-8, time zone Asia/Seoul, PC name delayos-pc, group wheel, and so on. The Windows files on the ESP (`EFI/Microsoft`, `EFI/Boot/bootx64.efi`) were untouched.
  - `delay-autoinstall finalize` (this ISO has no unit, so it was added and run): DELAYSETUP deleted → DelayOS 26 → 32 GB → recovery partition 2 GB (DELAYOS-RE) → 30 GB, WinRE and NTFS untouched, and it booted normally after a restart.
  - Fixed in this test: `/var/log/delay-autoinstall.log` was hidden under the `@log` subvolume (it now mounts `@log` and copies).
- **End to end on a real Windows 11 (2026-11-30)**: Windows 11 Enterprise evaluation 26H2 (official ISO, sha256 verified), VMware UEFI + **Secure Boot on**, 80 GB disk
  (EFI 260 MB · MSR · C: 78.7 GB · WinRE 1 GB), DelayOS 2026.11.30 ISO (an existing file + .sha256). The wizard was operated by clicking over VNC.
  - On the first run it rejected the ISO → cause: Windows' CDFS cannot see the real file names of the DelayOS ISO (no Joliet, `VMLINUZ_LINUX_DELAYOS`). → Fixed by reading the ISO directly (`Core/IsoImage.cs`, Rock Ridge).
  - Preparation: C: 78.7 → 53.5 GB (`Resize-Partition`), DELAYSETUP 5.2 GB, 272 files copied and the airootfs sha512 verified, `bcdedit` entry "DelayOS Setup" (first because of Secure Boot + bootsequence),
    Fast Startup off, scheduled task. About 3 minutes. Both "Undo everything without installing" in the middle of the screen and "Cancel" during the copy restored the C: size, partitions, boot entry, Fast Startup, and scheduled task to their original state.
  - Restart → the firmware ran the shim on DELAYSETUP → `Verification failed` → MokManager: Enroll key from disk → **DELAYSETUP** → `delayos-general-ca.cer` → Yes → Reboot
    → "DelayOS Setup" was first, so it started from DELAYSETUP again → live session (Secure Boot on), kernel arguments intact.
  - The first unattended install **failed** (grub-mkconfig: when os-prober found Windows, bash printf rejected GRUB's Korean translation `%2$s에서 %1$s 발견`). The failure handling worked as designed:
    it deleted the partition it created, `EFI/DelayOS` on the ESP, and the new firmware entry, moved Windows to the front of the boot order, and left a result file on DELAYSETUP. → Fixed so that `delay-grub-ko` exports `LC_MESSAGES=C.UTF-8`
    (the Korean dual-boot install with Calamares would have failed for the same reason).
  - The second run (the fixed files were overlaid with `DELAY_AUTOINSTALL_OVERLAY`) succeeded: installed only into the 20 GB free space, account entered on the progress screen, Secure Boot chain installed (`SB_MOK=enrolled`), a Windows entry in the GRUB menu,
    restart → logged in to DelayOS (Secure Boot on) → Welcome app. First-boot cleanup: DELAYSETUP deleted, DelayOS 20 → 25.2 GB (the recovery partition was not created because the size was under 30 GB).
  - Restart into Windows (BootNext) → the scheduled task opened the helper and showed "DelayOS has been installed" → OK cleaned up the BCD entry and the scheduled task.
    The 50 MB file created beforehand and the sha256 of `ntoskrnl.exe` and `winload.efi` were unchanged, and `Repair-Volume -Scan` found no errors. The WinRE partition was also unchanged.
  - Creating a USB: only the virtual USB disk (16 GB) appeared as a candidate (the two internal disks did not) → confirmation window → after writing, the sha256 read back matched the ISO. Fixed a problem in this test where the window froze during write/read.
  - BitLocker (turned on with a password protector + recovery key because the VM has no TPM): detection, "Show recovery key" (confirmed it is not left in the log file), "Another drive" (RAW 40 GB → GPT initialization, re-planned after the MSR Windows created):
    during preparation it showed `Protection Off (3 reboots left)`, and on undo it went back to `Protection On`. After C: was shrunk, "Next to Windows" was blocked for lack of space and showed the reason.
  - The minimum of 30 GB for "Full" did not fit on an 80 GB disk, so the minimum size was lowered to 20 GB (Full) / 15 GB (Minimal) (actual usage right after install: 8.5/6.5 GiB).
- **Again with the 2026.12.01 ISO, end to end with nothing inserted by hand (2026-12-01)**: a freshly installed Windows 11 Enterprise evaluation 26H2 VM (UEFI, Secure Boot on, 80 GB), a `DelayOS-Setup.exe` freshly built from this repository,
  the "Minimal" configuration, 21 GB "Next to Windows".
  - Restart → MokManager (DELAYSETUP → `delayos-general-ca.cer`) → once the live session opened, **`systemd.wants=delay-autoinstall.service` started the service and the progress screen by itself**
    (nothing was inserted by hand). Entering the account on the progress screen finished the install, and after a restart I logged in to DelayOS (Secure Boot on, `SB_MOK=enrolled`).
  - Result of the "Minimal" configuration: `/var/lib/delay/edition` = `minimal`, `/etc/delay/mode.conf` = `MODE=minimal`, `delay-perfmode get` = minimal, 0 failed units.
  - `grub-mkconfig` (when os-prober finds Windows, with `delay-grub-ko`'s `LC_MESSAGES=C.UTF-8`) succeeds in a Korean environment and the GRUB menu has a Windows entry.
    The Korean dual-boot install with Calamares (the same Windows VM, "Install alongside") also succeeded, the GRUB menu showed DelayOS and Windows together, and both booted.
  - After restarting into Windows, the helper showed "DelayOS has been installed", and after OK the BCD entry and scheduled task were gone. The 50 MB file created beforehand, `ntoskrnl.exe`, and `winload.efi` had
    unchanged sha256 and `Repair-Volume -Scan` found no errors. The same sha256 held on the Calamares side (after shrinking NTFS).
  - Observed while testing: a Windows restored from a snapshot (with memory) took about 85 minutes on its first shutdown with "Updates are underway" (a Windows-side issue, unrelated to DelayOS). For test VMs it is better to take snapshots while powered off.
- Not verified:
  - The Linux side of "Another drive" (the path that newly creates an EFI partition on that disk), real PC firmware, BitLocker with a TPM (this VM has no vTPM), and actually booting from a created USB.

## Test Windows VM

`C:\Users\asdf\BrookOS-vm\test\wintest\wintest.vmx` (kept powered off). To create it: `windows-setup\vmtest\new-wintest.ps1 -WinIso <Windows 11 evaluation ISO>`.
UEFI + Secure Boot, 4 vCPU, 8 GB, SATA 80 GB (+ an empty SATA 40 GB `otherdisk.vmdk`, USB 16 GB `usbstick.vmdk`), no vTPM (Workstation attaches one only to encrypted VMs; the installation skipped the TPM check with LabConfig),
VMware Tools, account `tester` (administrator, no UAC prompt, auto-login), VNC 127.0.0.1:5938. The password is in `vm-pass.txt` next to the `.vmx` (not in the repository). Shared folder `iso` (host `BrookOS-vm\iso`).
Guest commands: `windows-setup\vmtest\wguest.ps1 ps -Cmd "..."` / `put` / `get` / `gui`. Open the wizard with `gui -Cmd C:\Windows\explorer.exe -ProgArgs C:\DelayOS\DelayOS-Setup.exe`
(it cannot be run directly because of the administrator manifest).
Current state: DelayOS (20 GB → 25.2 GB, Secure Boot chain, DelayOS key enrolled in MOK) is installed next to Windows, and the firmware boot order has DelayOS first. To start Windows, run
`sudo efibootmgr -n <Windows Boot Manager number>` in DelayOS and restart, or use the firmware boot menu. BitLocker was turned off after testing (the BitLocker password used for testing is in `bitlocker-pass.txt` next to the `.vmx`). To test again from scratch, creating a fresh VM is cleanest.
