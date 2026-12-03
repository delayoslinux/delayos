# Switching to Windows (delay-winboot)

Some games cannot run on Linux because of kernel-level anti-cheat (Valorant, League of Legends, Fortnite, PUBG, and others).
With one click, DelayOS runs them in the **real Windows installed on this PC**, and returns to DelayOS when you finish the game.

## An honest description: what actually happens

This is not magic. It is a **dual-boot restart**. It is neither a virtual machine nor Wine.

1. When you click a game in DelayOS, a full-screen switch screen appears (black background + DelayOS logo + "Switching to Windows…" (Windows로 전환 중…)).
   By default there is no confirmation window such as "Restart now?".
2. DelayOS writes a small request file saying "which game to launch" to the EFI System Partition (ESP),
   and tells the firmware to boot Windows **for the next boot only** (UEFI `BootNext`). The default boot order is not changed.
3. Open apps are closed, you are logged out, and the PC restarts. The shutdown screen is Plymouth (same logo), so no text is visible.
   The restart happens only after Plasma has actually ended the session. If an app with unsaved work asks "Save changes?", that window is visible (the switch screen
   goes away when the logout is requested), and if you cancel there, the switch is cancelled too: the Windows boot reservation and the request file are deleted and "Did not switch to Windows"
   (Windows로 전환하지 않았습니다) is shown. (Previously, `systemctl reboot` ran unconditionally 20 seconds after the logout request, which lost unsaved work.)
4. When Windows starts and you log in, the **Windows integration helper** that you installed once reads and deletes the request file, then launches the game.
5. When the game ends, the helper shows a 10-second countdown window (with a "Stay in Windows" button),
   sets the next boot only to DelayOS (`bcdedit /set {fwbootmgr} bootsequence {DelayOS entry}`), and restarts.

What cannot be hidden:

- The **motherboard/manufacturer logo (POST screen)** is briefly visible at every restart. The firmware draws it, so the OS cannot remove it.
  (You can shorten it with "Fast Boot" or "Hide logo" in the BIOS.)
- The Windows login screen: unless you turn on **automatic login**, you have to enter a password/PIN once before the game starts.
- On the way back, the GRUB menu may be visible for the configured time (3 seconds by default).
- The switch takes roughly 30 seconds to 1 minute, depending on the PC (not two restarts: one on the way there, one on the way back).

## Requirements

- Windows 10/11 installed on the same PC (dual boot). Without Windows, no Windows games appear in the Start menu.
- Install the integration helper in Windows **once** (below).
- Windows automatic login, if you want to get to the game without any clicks.
- The game must be installed in Windows. If it is not, you can start the installation from DelayOS Store › Windows games (see "Installing Windows games" below).

## One-time setup

1. In DelayOS, press Settings › App support (앱 지원) › **Switch to Windows** (Windows 전환) › "Install helper" (도우미 설치), or click a Windows game for the first time and a guide window appears.
   Press "Go to Windows" (Windows로 이동): the installer files are prepared and the PC restarts into Windows.
2. In Windows:
   - If `C:\DelayOS-연동\DelayOS-Windows-연동.cmd` exists, double-click it (it asks for administrator rights).
   - If it does not exist (when Windows is in Fast Startup/hibernation state or uses BitLocker, nothing is written to C:),
     right-click the Start button, open **Terminal (Admin)**, and enter the following two lines:
     ```
     mountvol S: /S
     S:\EFI\DelayOS\winboot\setup.cmd
     ```
   - The same files are also in `/usr/share/delayos/winboot/windows/` on DelayOS, so you can also carry them over on a USB stick and run them.
3. Optional choices the helper asks about (each is applied only if you agree):
   - Hide the Windows boot logo/spinning dots (`bcdedit /set {current} bootuxdisabled on`). If BitLocker is in use, this is not touched.
   - Turn off Fast Startup (recommended for dual boot).
   - Automatic login: the helper **does not store your password.** It only opens Windows' "User Accounts" (netplwiz) window,
     where you uncheck "Users must enter a user name and password…". You can also use Microsoft's Sysinternals Autologon.
     Turn on automatic login only knowing that anyone who powers on the PC can then use that account.
4. Use "Return to DelayOS" (DelayOS로 돌아가기) in the Start menu to come back to DelayOS. Your games now appear under **Windows games** (Windows 게임) in the DelayOS Start menu.

Uninstall: run the same `.cmd` again and choose `2` (uninstall). It deletes the scheduled tasks, shortcuts, `C:\ProgramData\DelayOS`, and the list files on the ESP, and
reverts the boot logo setting.

What the helper installs in Windows:

| Item | Contents |
|---|---|
| `C:\ProgramData\DelayOS\winboot\` | `agent.ps1`, `messages.ko.json`, settings/log, `downloads\` (temporary storage for installer files, deleted after installation) (writable by administrators only: at every installation the owner of this folder and of `C:\ProgramData\DelayOS` is reset to Administrators, the permissions to Administrators and SYSTEM full / Users read, and folders or links (junctions) that another user created beforehand are deleted and recreated) |
| Scheduled task `\DelayOS\WinBoot-Agent` | At logon / on resume from sleep, highest privileges. Check for a request → launch the game → wait for it to end → return |
| Scheduled task `\DelayOS\WinBoot-Launch` | On request, **normal privileges**. The game is always launched without administrator rights |
| Scheduled task `\DelayOS\WinBoot-Return` | On request, highest privileges. "Return to DelayOS" |
| Start menu shortcut "Return to DelayOS" | Restarts into DelayOS manually at any time (no UAC prompt) |

If there is no request file (Windows was started as usual), the helper only refreshes the game list and exits. It launches nothing.

## Supported games: all of them

This is not a fixed list. Three sources are combined.

1. **Automatic detection (recommended path)**: every time Windows starts, the Windows helper exports the list of installed games and their icons (PNG, 64px) to the ESP, at
   `\EFI\DelayOS\winboot\inventory.json` and `icons\`. DelayOS reads this at login and creates
   a Start menu entry for each game (`~/.local/share/applications/delayos-wingame-<id>.desktop`, category "Windows games").
   DelayOS does not read NTFS directly, so this works regardless of Fast Startup/hibernation/BitLocker.
   - Steam: `libraryfolders.vdf` + `appmanifest_*.acf` → `steam://rungameid/<appid>`
   - Epic Games: `C:\ProgramData\Epic\EpicGamesLauncher\Data\Manifests\*.item` →
     `com.epicgames.launcher://apps/<namespace>%3A<item ID>%3A<AppName>?action=launch&silent=true`
     (the format the Epic launcher uses for desktop shortcuts)
   - Riot: Valorant, League of Legends (`RiotClientServices.exe --launch-product=… --launch-patchline=live`)
   - Ubisoft Connect: registry `Ubisoft\Launcher\Installs` → `uplay://launch/<id>/0`
   - Battle.net, EA app, Nexon, and others are not detected automatically. Use "Add manually" below.
2. **Default list** `/usr/share/delayos/winboot/games.json`: Valorant, League of Legends, Fortnite, PUBG, Apex Legends,
   Rainbow Six Siege, plus Call of Duty, Battlefield 6, EA SPORTS FC 26, F1 25, Destiny Guardians, Escape from Tarkov, Delta Force, Rust,
   and GTA 5 installed through Steam (for GTA 5, end detection is based on the install folder). It contains Korean names, process names for end detection, and anti-cheat descriptions, and is merged with automatically detected games through `aliases`.
   Before the helper is installed, only Valorant, League of Legends and Fortnite are shown in advance; after installation **only games that are actually installed** are shown.
   An administrator can add entries in the same format to `/etc/delayos/winboot/games.d/*.json`.
3. **Add manually**: Settings › App support › Switch to Windows › "Add Windows game" (Windows 게임 추가) (or `delay-winboot --add`).
   Enter the Windows-side executable path (`D:\Games\X\X.exe`) or a launcher address (`steam://…`, `battlenet://…`, etc.).
   If you choose a `.exe` on a Windows drive mounted in DelayOS with "Browse" (찾아보기), the path is converted to Windows format,
   but the drive letter is a guess (the drive with the Windows folder is `C:`, the others are `D:`), so check it.
   The list is stored in `~/.config/delayos/winboot-games.json`.

Windows Engine integration: when a `.exe` is opened and matches an `exe_names` entry of the default list (for example `VALORANT.exe`, `Install VALORANT.exe`),
instead of running it with Wine, a "Run in real Windows" (실제 Windows에서 실행) window is shown (with "Open here anyway" (그래도 여기서 열기) also available).
The error window of a program that failed under Wine also has a "Run in real Windows…" button, so you can add it manually right away.

### Detecting game exit

- For games whose process names are known (the default list, Riot, Epic's `LaunchExecutable`), the game counts as ended when that process has appeared and then all of them are gone.
  League of Legends only counts as ended when the client (`LeagueClient*`) is closed too (so it is not restarted after every match).
- Other games are based on the **install folder**. It counts as ended when no process is running from an executable inside the install folder
  (including the case where a launcher hands over to the game itself).
- If neither the install folder nor the process name is known (when only a launcher address was added manually), it does not return automatically.
  Use the DelayOS icon in the notification area (tray) or **"Return to DelayOS"** in the Start menu. This manual return is always available.
- If the game does not start within 30 minutes, automatic return is switched off. If the game appears again during the countdown (relaunch after a patch, etc.), the return is cancelled.
- Change the wait time with `[WinBoot] ReturnDelay=10` (seconds, 0 for immediate) in `~/.config/delayosrc`.

## Installing Windows games (DelayOS Store › Windows games)

Even if the game is not yet in Windows, you can start the installation from DelayOS with one click.
Press **Install** (설치) under **Windows games** on the left of DelayOS Store (shown only when Windows and the integration helper are present),
or run `delay-winboot --install <game ID>` / `delay-winboot --install-launcher <steam|epic|riot|battlenet|ea|ubisoft>`.
For games that are already installed, the button changes to **Play** (플레이). Every button carries the note "Switches to Windows to install. You have to log in yourself." (Windows로 전환해서 설치합니다. 로그인은 직접 해야 합니다.)

### An honest description

- The installation happens **inside Windows**. DelayOS only writes "what to install" and restarts into Windows (same method as the switch above).
- **Logging in is not done for you.** The ID, password and two-step verification of Riot, Epic Games and Steam accounts must be entered in Windows yourself,
  and the "Install" button inside the launcher (to confirm the install location) must also be pressed by you. DelayOS and the helper do not handle account information.
- During installation, **it does not return automatically.** While tens of GB are downloaded, the PC stays in Windows.
  The DelayOS icon in the notification area (tray) and **"Return to DelayOS"** in the guide window at the bottom right are always available,
  and if you check **"Return to DelayOS when installation finishes"** (설치가 끝나면 DelayOS로 돌아가기), it returns after a countdown once it detects that the installation is done (off by default).
- Installer files are downloaded **only from each company's official servers.** Unofficial mirrors are not used.

### The sequence in Windows

1. On login, the helper (`agent.ps1`, version 1.1 or later) reads and deletes the request (`"type": "install"`) and shows a guide window at the bottom right.
2. If the launcher is already there, the download is skipped. If not, the official installer is downloaded to `C:\ProgramData\DelayOS\winboot\downloads`
   (a folder only administrators can write to) (`curl.exe`, https only, retried several times on failure).
3. **Digital signature check**: it is run only when the `Get-AuthenticodeSignature` status is `Valid` and the signer is that company.
   Otherwise the file is deleted and a window saying "Installation aborted" (설치를 중단했습니다) is shown. The address host and the list of signers are kept separately inside the helper,
   so even if the request DelayOS sent is wrong, files from anywhere else are not run.
4. Run the installer. It installs silently only where the company supports that (table below). For the rest, the installer window appears and the guide window tells you what to press.
5. Once the launcher is installed, it opens the game installation inside the launcher (Steam `steam://install/<appid>`, Epic `com.epicgames.launcher://apps/<AppName>?action=install`,
   Riot `RiotClientServices.exe --launch-product=<game> --launch-patchline=live`). Here you **log in yourself** and press install.
6. The helper checks every 30 seconds whether the game is installed. When done, it immediately exports the game list (`inventory.json`) again,
   so when you return to DelayOS the game appears under **Windows games** in the Start menu and in the Store (the list is also exported once more when you press "Return to DelayOS").
7. For items where the automatic download ultimately fails or that have no address (Riot Client alone), the **official download page** is opened in the default browser.

| Launcher | Official installer | Signer | Install method | Install completion detection |
|---|---|---|---|---|
| Steam | `cdn.akamai.steamstatic.com/client/installer/SteamSetup.exe` | Valve Corp. | Silent (`/S`, no UAC window) | `StateFlags` of `appmanifest_<appid>.acf` contains 4 (installation complete) |
| Epic Games Launcher | `launcher-public-service-prod06.ol.epicgames.com/…/EpicGamesLauncherInstaller.msi` | Epic Games Inc. | Silent (`msiexec /i … /qn /norestart`) | `Manifests\*.item` exists and `bIsIncompleteInstall` is not set |
| Riot (Valorant, League of Legends) | `valorant.secure.dyn.riotcdn.net/…/live.live.kr.exe`, `lol.secure.dyn.riotcdn.net/…/live.kr.exe` (for Korean servers) | Riot Games, Inc. | Click through the installer window yourself (silent install not supported) | Estimate: the install folder reaches a certain size (Valorant 15GB, LoL 8GB) and does not grow for 2 minutes |
| Battle.net | `downloader.battle.net/download/getInstallerForGame?…BATTLENET_APP…` | Blizzard Entertainment, Inc. | Click through the installer window yourself | Launcher executable |
| EA app | `origin-a.akamaihd.net/EA-Desktop-Client-Download/installer-releases/EAappInstaller.exe` (the address the download button on ea.com points to) | Electronic Arts, Inc. | Click through the installer window yourself | Launcher executable |
| Ubisoft Connect | `static3.cdn.ubi.com/orbit/launcher_installer/UbisoftConnectInstaller.exe` | Ubisoft Entertainment | Click through the installer window yourself | Launcher executable |
| Riot Client (standalone) | There is no standalone installer → opens the `riotgames.com/ko` page | | | |

Games in the default list: Valorant and League of Legends (Riot), Fortnite (Epic), PUBG, Apex Legends and Rainbow Six Siege (Steam).
For other games, install the launcher and then install the game yourself in Windows; from then on it is detected automatically.
Addresses and install methods are in `launchers` and in each game's `install` in `/usr/share/delayos/winboot/games.json` (administrator additions: `/etc/delayos/winboot/games.d/*.json`).
Games you added manually (`~/.config`) and the list reported by Windows cannot become install requests (the installer runs with administrator rights, so only root-owned lists are trusted).

### Korean

DelayOS is a Korean system, so installation is also Korean-based.

- Riot: uses the **installer for Korean servers** that the official Korean sites (playvalorant.com/ko-kr, leagueoflegends.com/ko-kr) provide.
- Steam: when the helper installs it fresh, it sets `HKCU\Software\Valve\Steam\Language` to `koreana` (the same value the Steam installer writes).
  Games installed through Steam follow the client language by default. If Steam is already installed, the language the user chose is not changed.
- What cannot be forced: Epic Games Launcher, Battle.net, EA app and Ubisoft Connect follow the **Windows display language** and have no supported way to specify a language
  (a Windows installed automatically by DelayOS is Korean, so they come up in Korean). The language inside the Riot Client and in games follows the account region/client settings.
  If something comes up in another language, change it in each launcher under Settings › Language.
- Even when a download page is opened, the Korean page (`/ko-kr`, `?l=koreana`) is opened.

### Anti-cheat requirements

The Windows games screen in the Store and the install confirmation window show this PC's **TPM 2.0 / Secure Boot status**
(`requirements` in `delay-winboot --status`: `tpm2`, `secureBoot`, `win11`. It is the same motherboard, so values read in DelayOS also apply to Windows).

| Game | Anti-cheat | What Windows 11 needs |
|---|---|---|
| Valorant | Riot Vanguard | TPM 2.0 + Secure Boot (without them: VAN9001/9003). Windows must be restarted once after Vanguard is installed |
| League of Legends | Riot Vanguard | TPM 2.0 (Secure Boot recommended) |
| Fortnite | Easy Anti-Cheat / BattlEye | Nothing for normal play. Tournament participation needs TPM 2.0 + Secure Boot |
| PUBG, Apex Legends, Rainbow Six Siege | BattlEye / Easy Anti-Cheat | Nothing |

If you press install for a game whose requirements are off, it does not switch right away but first tells you in a confirmation window. Otherwise it follows the "Confirm before switching" setting (default: switch immediately).

### Helper version

Installing games needs Windows helper **1.1 or later**. If you press install on a PC with 1.0 installed, DelayOS prepares new installer files and
shows the notice "The Windows integration helper must be updated" (Windows 연동 도우미를 업데이트해야 합니다). In Windows, run `DelayOS-Windows-연동.cmd` (or `setup.cmd`) again
and choose `1` (reinstall/update). The 1.0 helper ignores install requests (because the request has no `launch` entry).

The current helper is **1.2**. The logon task of 1.1 and earlier (started with `conhost.exe --headless`) sometimes ended with 0x80070003 right after Windows came up,
so the game did not start automatically (every time in the 2026.11.28 VM test). 1.2 starts PowerShell directly in a hidden window (with the working folder specified),
and tries twice: 3 seconds after logon and 40 seconds after (a safety net). If you click a game on a PC with 1.1 or earlier installed, the update notice above appears first.

## Settings

Settings › App support › Switch to Windows:

- Status: whether Windows was found, whether the integration helper is installed, whether automatic login is on.
- **Confirm before switching** (전환 전에 확인) (default off): when on, it asks once before switching. (`[WinBoot] Confirm`)
- **Switch screen text** (전환 화면 문구) (default on): you can hide the "Switching to Windows…" text. (`[WinBoot] SplashText`)
- Add/remove Windows games.

## Safety measures

Cases where the switch is blocked and the reason is given in Korean:

- No Windows boot entry was found.
- BitLocker + only booting through GRUB/systemd-boot is possible (because it would ask for the recovery key).
- On legacy BIOS boot, when Windows is in hibernation/Fast Startup state or uses BitLocker (because the request file must be written to NTFS).
- On a `/boot` layout (Btrfs/LVM/RAID) where GRUB cannot store one-time boot information, when only the GRUB method can be used.

Cases that only warn:

- **BitLocker (UEFI)**: DelayOS does not go through GRUB but has the firmware start the Windows boot manager directly (BootNext), so
  the TPM measurements look the same as a normal Windows boot and it usually does not ask for the recovery key. Depending on firmware settings/updates it might ask, though, so
  check your recovery key beforehand (Microsoft account › Devices › BitLocker recovery key). This notice is shown once, the first time, in a confirmation window.
- Windows in hibernation/Fast Startup state (UEFI): **the switch is blocked** (since 2026-12-01; before that it only warned). A hibernated Windows
  sleeps with the ESP mounted (the boot configuration BCD is there, and the helper also opens it at every logon), and when it wakes it
  keeps writing with the FAT state it remembers, so it can overlap with files DelayOS wrote in the meantime and corrupt the ESP. Detection: "hibernated" (14) from `ntfs-3g.probe`, or the `hibr` header of
  `hiberfil.sys`. In Windows, turn it off with "Restart" in the Start menu (a full shutdown) or turn off Fast Startup.
  BitLocker drives cannot be read, so this is not detected for them. If the FAT "dirty" flag of the ESP is on (Windows was switched off while writing), it only warns.

Other:

- If the switch did not actually happen (power cut, etc.), the leftover request and one-time boot setting are deleted at the next DelayOS login.
  If you start Windows by hand before that, the requested game may run once.
- Permissions: `pkexec /usr/lib/delayos/delay-winboot-helper` does not ask a locally logged-in active user for a password
  (`org.delayos.winboot` polkit policy). This helper can only write the request file from verified game information and set the next boot to Windows.
  The path of a manually added game is also run in Windows with **normal user privileges** only.

## Behavior and limits by boot method

| Environment | Method | Notes |
|---|---|---|
| UEFI (default) | `efibootmgr --bootnext <Windows Boot Manager>` | Most stable. Compatible with BitLocker |
| UEFI + systemd-boot | If the above fails, `bootctl set-oneshot auto-windows` | Windows must be on the same ESP. Blocked with BitLocker |
| GRUB (UEFI fallback/legacy BIOS) | `grub-reboot <Windows entry from os-prober>` | `/boot` must be a file system GRUB can write, such as ext4. Blocked with BitLocker |

- To force a method, set `method=efi|systemd-boot|grub` in `/etc/delayos/winboot.conf`.
- Request file location: on UEFI, **the ESP that holds the Windows boot manager** (`\EFI\DelayOS\winboot\request.json`).
  It is a FAT partition. If Windows is in hibernation/Fast Startup state, nothing is written (above). It is fine to have two disks and two ESPs.
  Legacy BIOS has no ESP, so `C:\ProgramData\DelayOS\winboot\request.json` is written with ntfs-3g (only if Windows was shut down cleanly).
- On legacy BIOS, no `bcdedit` setting is needed on the way back (GRUB is in the MBR, so a restart boots DelayOS by default).
  On UEFI, even if the DelayOS firmware entry is not found, if DelayOS is first in the boot order a plain restart brings you back.
- Some firmware ignores `BootNext` or changes the boot order to Windows-first after a Windows update. In that case, put DelayOS first in the BIOS.
  On a Windows that DelayOS installed itself (below, "Windows game support"), this is restored automatically: the Windows helper at every logon
  (`delayos_first` in `config.json`), and DelayOS at every power-on (`delay-winsetup-finalize.service`), put DelayOS back first in the boot order.
  The boot order of an ordinary dual-boot PC that you set up yourself is not touched.
- The integration helper only works when you log in with the Windows account it was installed under.
- DelayOS booted from a live USB does not create Windows game entries.

## Commands and files

```
delay-winboot --game <id> [--yes] [--dry-run]   switch (--dry-run: shows only the switch screen for 4 seconds)
delay-winboot --install <id> [--yes]            switch to Windows and install a game from the default list
delay-winboot --install-launcher <launcher> [--yes]  install only the launcher (steam|epic|riot|battlenet|ea|ubisoft)
delay-winboot --store-json                      data for the Store's Windows games screen (no root needed)
delay-winboot --add [--file X.exe] | --remove <id> | --list [--json]
delay-winboot --setup                            integration helper installation guide
delay-winboot --status                           JSON status (also refreshes the game list cache)
delay-winboot --session-start                    login hook (org.delayos.WinBootSync.desktop → /usr/lib/delayos/delay-winboot-session: the shell decides first,
                                                  exit code 10 if there is no Windows; docs/en/system-optimization.md 14.6)
```

| Path | Role |
|---|---|
| `/usr/bin/delay-winboot`, `/usr/share/delayos/winboot/{wbgames.py,wbui.py,qml/}` | User side (PySide6 + QML) |
| `/usr/lib/delayos/delay-winboot-helper` | Root side: `status`, `arm` (`--install`, `--install-launcher`), `disarm`, `install-helper` |
| `/usr/share/polkit-1/actions/org.delayos.winboot.policy` | pkexec without a password |
| `/usr/share/delayos/winboot/games.json` | Default game list + install information (`launchers`, `install`) |
| `/usr/share/delayos/apps/store/` (`storeback.wingames`, `qml/main.qml`) | The Store's Windows games screen (`delay-store --windows`) |
| `/usr/share/delayos/winboot/windows/` | Windows helper (`DelayOS-Windows-연동.cmd`, `install.ps1`, `agent.ps1`, `messages.ko.json`) |
| `/var/cache/delayos/winboot/` | Game list and icons read from the ESP |
| `/etc/xdg/menus/applications-merged/delayos-windows-games.menu` | Start menu "Windows games" category |

For problems on the Windows side, look at `C:\ProgramData\DelayOS\winboot\agent.log`.

Development note: write `.ps1` files in ASCII only (Windows PowerShell 5.1 reads files without a BOM as ANSI). Korean text goes in `messages.ko.json` (UTF-8).

---

# Windows game support: invisible automatic Windows installation (delay-winsetup)

The Windows switch above presupposes a **PC that already has Windows installed**. On a PC without Windows (or an installation that uses the whole disk for DelayOS),
the installer's **"Windows game support"** (Windows 게임 지원) option automatically installs a real Windows 11 next to DelayOS.
The user does not deal with dual boot. The Windows partition is not visible in the DelayOS file explorer and does not appear in the boot menu,
and the only way to Windows is the Windows games in the Start menu (= the Windows switch above).

## An honest description

- It installs **real Windows 11** on a separate partition, not a virtual machine. That is why kernel anti-cheat games run.
- It uses disk space: the Windows partition (100GB by default, 64GB minimum) + a temporary 2GB partition used only during installation (returned to DelayOS when finished).
- Windows installation files are downloaded **only from Microsoft's official servers.** Unofficial mirrors are not used, and the public ISO does not contain Windows.
  In the order below, if an earlier method is blocked or fails, it automatically moves on to the next (details below in "Order for obtaining the Windows installation files").
  1. The ESD from the Media Creation Tool catalog (about 5GB, Korean, English if unavailable)
  2. The edition file from the Windows Update servers (UUP) (about 3.3GB, the latest build)
  3. The ISO from the microsoft.com software download page (about 8.7GB)
  4. If none of them works, a notice asking you to specify an ISO/USB you downloaded yourself
  With any method, the file is checked against the hash Microsoft publishes (SHA-256; SHA-1 for the older catalog) and discarded if it differs.
- Windows is installed **together with DelayOS, during the DelayOS installation.** The download starts the moment you turn the option on in the installer, and the Windows image is
  extracted from Linux directly onto the Windows partition while the DelayOS files are being copied (wimlib). After the restart, only the Windows first-time setup runs once, automatically.
- The switch is still a restart (once on the way there, once on the way back). The motherboard logo cannot be hidden.
- DelayOS does not provide a Windows license. Please read "Activation" below.

## Requirements

| Condition | Reason |
|---|---|
| UEFI boot | It is not installed on legacy BIOS |
| TPM 2.0 (`/sys/class/tpm/tpm0`, `tpm_version_major` = 2) | Requirement of Windows 11 and Vanguard (Valorant). Without it the option cannot be turned on. Turn on fTPM/PTT in the BIOS |
| GPT disk, and space for Windows + 2GB + at least 20GB for DelayOS (the install page subtracts another 4GB for the EFI and recovery partitions. If the chosen size does not fit, it is reduced to what fits) | |
| Internet (or a Windows ISO you already have, see "Using your own Windows ISO" below) | Downloading the installation files |
| An installation that does not use disk encryption (LUKS) | This option is skipped on encrypted installations |
| **Secure Boot** | Valorant (Vanguard) runs on Windows 11 only when Secure Boot is **on**. See "Secure Boot" below |

If Windows boot files already exist on the same EFI system partition (an installation that kept an existing Windows), nothing is touched and the option is skipped.
That Windows can be used as it is with the Windows switch above.

## Activation (only the official methods)

DelayOS does not use KMS emulators or activation bypass tools, and never will. There are three ways to get activated.

1. **The genuine key built into the PC (OEM)**: a PC sold with Windows installed has a product key in the motherboard firmware (the ACPI `MSDM` table).
   If the installer finds it, it tells you "The genuine Windows key built into this PC was found" (PC에 내장된 Windows 정품 키를 찾았습니다). If you choose the edition that PC originally came with (mostly Home),
   Windows reads that key directly and is activated automatically when it connects to the internet. DelayOS does not write or log this key in any file
   (it only registers the key Windows read, using `slmgr /ipk` inside Windows). If the edition differs, registration fails and it is not activated.
2. **Digital license**: if Windows 10/11 of the same edition has ever been activated on this PC, then even without a key, when it connects to the internet
   Microsoft's servers recognize the hardware and activate automatically.
3. **Entering a product key yourself**: a key entered in the installer is registered with `slmgr /ipk` at the first Windows login, and the temporary file is deleted right away.
   You can also enter it later under Windows Settings › System › Activation.

If none of these applies, an **unactivated Windows** is installed. Games run, but an "Activate Windows" watermark appears in the corner of the screen,
personalization such as background, colors and theme cannot be changed, and Settings keeps showing an activation notice. Terms of use follow the Microsoft license.

Note: the automatic installation files only contain the **generic installation key** Microsoft publishes (for selecting the edition; it does not activate).

## Installation process

1. In the installer, after the software step, turn on the switch at **"Do you play Windows games too?"** (Windows 게임도 하시나요?) (off by default).
   You choose the space to give Windows, the edition (Home/Pro, Korean), an optional product key, the gaming cleanup (on by default), and the path of an ISO you already have.
   The moment you turn the switch on, **the Windows 11 download starts** (`delay-winsetup prefetchd`, a small helper that starts together with the installer and listens only on 127.0.0.1).
   The page shows "Downloading ahead… x / y GB" (미리 받는 중… x / y GB), and it keeps downloading while you choose the remaining steps. The disk is not ready yet,
   so the first part (as much as memory allows, at most 4GB) is downloaded into memory, and when the installation starts and the new DelayOS partition is mounted, it is moved into it
   (`/var/cache/delayos/winsetup`) and the download continues there. If you turn the switch off again, what was downloaded is discarded. If there is no internet, the page tells you so.
2. When you press "Install now" (지금 설치), DelayOS is installed as usual, and **at the same time**
   - the **end** of the newly created (still empty) DelayOS partition is shrunk to create the `DelayOS-WinSetup` (FAT32, 2GB) and `DelayOS-Windows` partitions,
   - when the download is finished (the hash is computed during the download), the image of the chosen edition is applied **directly from Linux** onto the Windows partition
     (ESD and UUP are applied as they are, without converting to WIM/ISO)
     (`mkntfs` + `wimlib-imagex apply`, NTFS-3G method, low I/O priority). The Windows installer's copy step (DISM) is not used.
   - only the Windows boot files and `boot.wim` for a short Windows PE stage (which only writes the boot files) are put on the temporary partition, along with the unattended installation files,
   - and the next boot only is set to that Windows PE (firmware entry "DelayOS Windows Setup" + `BootNext`).
   The installation progress screen shows "Downloading Windows 11… (about n minutes left)" (Windows 11 다운로드 중… (약 n분 남음)) and "Installing Windows… x / y GB" (Windows를 설치하는 중… x / y GB). If the download finishes before DelayOS does,
   the installation time is almost the same as without Windows (see the measurements below).
   **When the internet is slow**: if the DelayOS installation is finished but the remaining download looks like it will take longer than 15 minutes, it does not wait. The partly downloaded files stay on the new system,
   and the installed DelayOS resumes the download with `delay-winsetup-bg.service` (lowest CPU/disk priority), applies Windows, and shows a notification when done.
   The first-time setup in step 4 below then runs at the next restart.
3. Final screen: "Windows is already installed. When you restart, the Windows first-time setup runs once automatically (a few minutes, you do not need to press anything) and DelayOS starts." (Windows는 이미 설치되었습니다. 다시 시작하면 Windows 첫 설정이 자동으로 한 번 진행되고(몇 분, 아무것도 누르지 않아도 됩니다) DelayOS가 시작됩니다.)
4. After the restart, only once and automatically: Windows PE (writes boot files, 1 second) → DelayOS comes up briefly and hands over to Windows by itself →
   Windows logo and "Getting devices ready" (Windows first-time setup; all first-run screens are skipped) → automatic login to the `DelayOS` account →
   integration helper installation and gaming cleanup (about 20 seconds; the Windows desktop is briefly visible at this point) → restart into DelayOS. Nothing is asked.
5. When DelayOS comes up, `delay-winsetup-finalize.service` deletes the temporary partition and returns it to DelayOS, deletes the installer boot entry, and
   hides Windows from the GRUB/systemd-boot menu. The "Windows Boot Manager" firmware entry is kept because the Windows switch uses it.
   From the first game switch after that, it goes straight to Windows (the first-time setup is already done).

Measurements (VM, 2026.11.28 public ISO + this change, Secure Boot on, 4 vCPU, 6GB, SATA SSD, download about 60MB/s):

| Step | Time | Does the user wait? |
|---|---|---|
| Download 8.1GB + SHA-256 after turning the option on | 2 min 33 s (starts while choosing pages, overlaps with the DelayOS copy) | No (concurrent with installation) |
| Applying the Windows image (wimlib) + preparing boot files | 1 min 6 s (overlaps with DelayOS installation work) | No |
| "Install now" → installation complete, Windows on | 3 min 19 s | Yes |
| "Install now" → installation complete, Windows off | (see the report below) | Yes |
| Restart → Windows first-time setup → DelayOS login screen | 4 min 16 s (of which about 2 min 40 s on the Windows side) | Yes, only once |
| Previous method (ISO downloaded at the end of installation, DISM in Windows PE, OOBE pages) | installation +4 min 20 s, 9 min after restart | |
| Game switch (click → game window in Windows) | about 30 seconds | Yes |
| Game exit → DelayOS | about 40 seconds (including the countdown) | Yes |

Settings of the Windows that gets installed:

- Korean, Korean keyboard (Microsoft IME), time zone Asia/Seoul. The hardware clock is read as UTC, like DelayOS (`RealTimeIsUniversal`).
- A local administrator account **DelayOS** without a password, automatic login. It does not require a Microsoft account or a network connection (`BypassNRO`).
  Because there is no password, anyone who powers on the PC can use that Windows (Windows blocks network logon for accounts without a password by default).
  Set a password in Windows if you want; then you have to enter the password once when switching.
- All privacy-related choices are off (optional diagnostic data, advertising ID, tailored experiences, suggested apps, location).
- **VBS + memory integrity (HVCI) on.** Some anti-cheats require or recommend it. In exchange, Windows game performance
  may drop a little (usually a few %, more depending on CPU and game). To turn it off: Windows Security › Device security › Core isolation › Memory integrity.
  If CPU virtualization (VT-x/AMD-V, SLAT) is off in the BIOS, Windows does not turn it on by itself.
- **BitLocker/device encryption off** (`PreventDeviceEncryption`), **Fast Startup and hibernation off**. This is because the EFI partition and firmware are shared with DelayOS.
- Integration helper installation (`install.ps1 -Unattended`): logon task, boot logo hiding, the "Return to DelayOS" shortcut.

Games and launchers (Riot Client, Steam, Epic, etc.) can be started installing from DelayOS Store › **Windows games** (above, "Installing Windows games"; you log in yourself).
For other programs, enter Windows through Settings › App support › Switch to Windows and install them there. In that Windows, motherboard/graphics drivers also have to be installed from Windows Update or
the manufacturer's site (a motherboard without a wired LAN driver may have no internet at first).

## Order for obtaining the Windows installation files

`delay-winsetup` (`download_windows`) tries the order below, and if one is blocked or fails, it deletes the remaining files and moves on to the next.
All addresses are limited to `*.microsoft.com`, and redirects to other places are rejected **before** the request is sent.

| Order | Source | Size (Korean) | Verification | Image |
|---|---|---|---|---|
| 1 | Media Creation Tool catalog: the catalog link inside MediaCreationTool.exe `go.microsoft.com/fwlink/?LinkId=2156292` (`Products-Win11-*.cab`, SHA-1, unpacked with `bsdtar`; Microsoft points it at the latest release, 26H2) and the fallback Download Center "products_25H2" `products.xml` (`download.microsoft.com/download/eb1cc454-…/products.xml`, SHA-256). Of the two, the consumer (CLIENTCONSUMER) x64 ESD of the newest build (26H2 first, automatically falling back to 25H2 and earlier if it cannot be fetched), ko-kr, or en-us if unavailable | ESD about 5.1GB | The hash in the catalog (the catalog is fetched over https; the ESD server `dl.delivery.mp.microsoft.com` only serves http, so the file is used only if the hash matches) | The build in the catalog (currently 26200.6584) |
| 2 | Windows Update (UUP): `fe3.delivery.mp.microsoft.com` (file list) / `fe3cr…` (links) / `tlu.dl.delivery.mp.microsoft.com` (files). The same request a Windows 11 26H2 PC makes when asking for updates (if there is no answer for 26H2, it asks again for 25H2, then 24H2; the list is `WIN_RELEASES` in `delay-winsetup`). It first downloads the Home and Pro edition files (`core_/professional_<lang>.esd`), then only the package ESDs/CABs needed according to the list of packages installed in that image (`Windows\servicing\Packages`) | about 3.8GB | SHA-256 from the update metadata for each file. The fe3/fe3cr certificates trust only two Microsoft roots (`/usr/share/delayos/winsetup/ms-wu-roots.crt`) | The base build of that version (26100.1): cumulative updates cannot be applied from Linux, so Windows Update fetches them after the first start |
| 3 | The ISO from the microsoft.com software download page (the old method) | about 8.7GB | SHA-256 published on the page | The build on the page |
| 4 | All failed: "Specify a Windows 11 ISO file you downloaded yourself and try again" (if a `Win11*.iso` exists on a connected USB stick, that is used) | | | |

- Every download uses **8 connections at once** with HTTP range requests (`DELAYOS_WINSETUP_CONNS`, 1 to 16). The file is preallocated at its final size (`fallocate`) and
  32MB chunks are written in place. A chunk is recorded as "done" only after all its bytes are written (`<file>.state`, saved after the data is written to disk),
  and when resuming, only that list is trusted and the remaining chunks are downloaded again from the start. Nothing is ever appended at the end, so an interrupted write cannot corrupt the file (A25).
  The hash is computed from the front while downloading, so there is almost no separate read time after the download is complete. If the hash differs, the file is discarded.
- Before the new DelayOS partition is mounted, at most `min(4GB, free memory − 3GB)` is downloaded into memory, and once it is mounted only the finished chunks are moved to disk and the download continues.
- ESD and UUP are not converted to WIM/ISO: `wimlib-imagex apply <ESD> <number> <partition>` (for UUP, package files via `--ref`), and `boot.wim` for Windows PE is
  exported separately **at the same time** as the apply, from the ESD's "Windows Setup" image (for UUP, WinRE). The CAB packages of UUP are unpacked with `bsdtar` and bundled into one uncompressed WIM that is referenced.
  No additional packages are needed (wimlib and bsdtar are already in the image).
- If applying or preparing Windows fails midway, the file system signatures of the Windows and temporary partitions are erased so that no half-installed Windows is left behind.
Measurements (2026.12.01, VM 4 vCPU / 8GB / SATA SSD, host line about 75MB/s; download started on the page before "Install now"):

| Source | Download + hash | Apply (wimlib) | "Install now" → installation done | Restart → DelayOS login screen |
|---|---|---|---|---|
| ESD (Home, default) | 5.07GB 110 s (overlaps with installation; 70 s alone) | 111 s (`boot.wim` export at the same time) | 3 min 28 s (Windows ready 40 s later than the DelayOS files) | 6 min 25 s (WinPE → Windows first-time setup → helper → DelayOS) |
| UUP (Pro, catalog blocked) | 3.77GB 258 s (the `tlu.dl…` server is slow, CAB bundling 10 s) | 80 s | 5 min 15 s (Windows ready 158 s later) | about 5 min 45 s (WinRE acts as Windows PE) |
| ISO, new method with 8 connections | 8.74GB 143 s (alone) | 234 s from a loop device on the same VM (same conditions as ESD 210 s, UUP 100 s) | | |
| ISO, old method with 1 connection | 8.74GB 148 s + SHA-256 5 s + address check 11 s (alone) | | earlier measurement 3 min 19 s | earlier measurement 4 min 16 s |

The download page API rejected requests with "Sentinel marked this request as rejected" after a few requests from the same IP (which is why ESD and UUP come first).

- For testing: use only one source with `DELAYOS_WINSETUP_SOURCE=esd|uup|iso` or the file `/run/delayos-winsetup/source`. `delay-winsetup iso-url` only checks all three sources.

## Gaming cleanup

The official Microsoft Windows 11 image has many apps and background features unrelated to games. The hidden Windows has one job, running anti-cheat games,
so the installer's **"Gaming cleanup"** (게이밍 정리) (on by default) tidies this up during the automatic installation. The image files themselves are not touched (applied exactly as Microsoft provided them), and
only **documented settings** are changed inside the installed Windows: policy registry values, user settings, service start types, scheduled tasks, removal of provisioned Store apps.
It does not delete system files or rip features out of the component store. So Windows Update and anti-cheat keep working, and it can be reverted.

What is turned off or removed (`/usr/share/delayos/winsetup/cleanup.ps1`):

| Category | Contents |
|---|---|
| Default apps (removal of provisioned Store apps) | Clipchamp, News, Weather, Bing Search, Get Help, Tips, Microsoft 365 (Office hub), Solitaire, Sticky Notes, People, Power Automate, To Do, Feedback Hub, Maps, Movies & TV, Phone Link, Cortana, Copilot, Dev Home, new Outlook, Mail/Calendar, Teams (personal), Family, Quick Assist, Widgets (Web Experience), and others. **Only names that appear exactly** in the list are removed |
| Consumer features | Automatic installation of suggested apps (Candy Crush and similar), recommendations/ads/tips in the Start menu, Settings and lock screen, the "Finish setting up your device" prompt, tailored experiences, advertising ID |
| OneDrive | Prevented from being installed for new accounts (removal of the default profile's `OneDriveSetup` startup entry + policy `DisableFileSyncNGSC`) |
| Copilot · Recall · Click to Do | Turned off by policy (`TurnOffWindowsCopilot`, `DisableAIDataAnalysis`, `AllowRecallEnablement=0`, `DisableClickToDo`) |
| Widgets · News · Chat icon | Turned off by policy (`AllowNewsAndInterests=0`, etc.), web results in search and "search highlights" turned off |
| Diagnostic data | The **minimum level** this edition allows (`AllowTelemetry=0`; on Home/Pro this is "required diagnostic data"), feedback notifications and CEIP off, services `DiagTrack` and `dmwappushservice` disabled |
| Lock screen · first-login animation | Turned off (not needed because of automatic login) |
| Startup programs | OneDrive, Edge autorun, and Teams startup entries removed. Edge startup boost/background running turned off (Edge and WebView2 **remain installed**). Startup program delay removed |
| Scheduled tasks | CEIP (Consolidator, UsbCeip), compatibility assessment (Compatibility Appraiser, ProgramDataUpdater, MareBackup), disk diagnostic data collection, feedback (Siuf), map updates |
| Services (disabled) | `DiagTrack`, `dmwappushservice`, `MapsBroker`, `RetailDemo`, `Fax`, `WMPNetworkSvc`. Only these six |
| Storage | Hibernation off (no `hiberfil.sys`), reserved storage off (frees about 6GB, `DISM /Set-ReservedStorageState`), Delivery Optimization upload to other PCs off |
| Game Bar | Background recording/capture off (`AllowGameDVR=0`). The Game Bar app and **Game Mode remain** |

What is not touched (stated at the very top of the script, and app removal has a double safeguard, `$AppxKeep`):

- **TPM, Secure Boot, VBS/memory integrity (HVCI)**: left on, as in the installation settings above.
- **Windows Security (Microsoft Defender), SmartScreen, firewall**: some anti-cheats check their state, so they are left alone. No exclusion paths are added either.
- **Windows Update** and its services (`wuauserv`, `UsoSvc`, `WaaSMedicSvc`, `BITS`, `DoSvc`): it has to receive security updates and the builds anti-cheat requires.
- **WMI (`Winmgmt`), Task Scheduler, Event Log**, and all other basic services. The Vanguard (`vgc`/`vgk`), Easy Anti-Cheat and BattlEye services are installed by the games and are not affected.
- **Microsoft Store, the Xbox app (Game Pass), Xbox services, Gaming Services, App Installer (winget)**, VC++/.NET/DirectX/WebView2/Edge.
- Basic tools such as Notepad, Calculator, Paint, Photos, Terminal, Snipping Tool, and Media Player.

Checking and reverting (in Windows):

- What was changed: `C:\ProgramData\DelayOS\winsetup\cleanup-state.json` (including values from before the change), `cleanup.log`.
- The current state (disk, memory, process count, TPM/Secure Boot/VBS/Defender state) as JSON:
  `powershell -ExecutionPolicy Bypass -File C:\ProgramData\DelayOS\winsetup\cleanup.ps1 -Phase Report`
- **Revert**: run `C:\ProgramData\DelayOS\winsetup\cleanup-undo.cmd` (it asks for administrator rights). It reverts registry values, services and scheduled tasks to their values from before the change, and
  shows the list of removed apps. Reinstall removed apps from the Microsoft Store. Hibernation and Fast Startup stay off because of dual boot.
- If it was skipped at installation and you want to apply it later, run the same script from an administrator PowerShell with `-Phase Machine`, then `-Phase User`, and restart.
- In DelayOS: `delay-winsetup status` shows "Gaming cleanup: applied/not applied" (게이밍 정리: 적용됨/적용 안 함).

Cases where the gaming cleanup is not applied: when the switch was turned off in the installer (`--cleanup off`), and when an **ISO not verified as an official Microsoft file** was used (below).

## Using your own Windows ISO

In the installer's "If you already have a Windows ISO file" field (Windows ISO 파일을 이미 가지고 있다면) or with `sudo delay-winsetup retry --iso <path>`, you can give one of the following.

- An ISO file (`/run/media/…/Win11.iso`)
- An optical drive with a disc in it, or a USB partition that the ISO was written to (`/dev/sr1`). The installer shows the drives it found as buttons.
- A folder with the extracted ISO contents (the folder that has `sources/`)

For an ISO you specify yourself, **Microsoft's SHA-256 is not required.** Instead, if the internet works, it is compared against the SHA-256 list (all languages) published on the Microsoft download page
(for a disc in a drive or a USB stick, only as much as the ISO image size is read and checked the same way):

- If it matches, it is **verified as an official file** → treated exactly like a downloaded one, and the gaming cleanup is applied.
- If it does not match or cannot be compared (a modified ISO, a self-made ISO, a folder, offline), it is **used as is without verification**, and that fact is left as a warning on the installer's final screen,
  in `/var/log/delayos-winsetup.log`, and in `delay-winsetup status`. Whether that image can be trusted is for the user to judge.
  Such an image is assumed to have been tidied already by whoever made it, so the **gaming cleanup is skipped** (it can be turned on with "Apply gaming cleanup to unverified ISOs too" in the installer, or with `--cleanup on`).

What differs with a modified (custom) ISO, and how DelayOS handles it:

| Situation | Handling |
|---|---|
| `install.wim` / `install.esd` / already split `install.swm` | All supported. The chosen image is applied directly from the ISO onto the Windows partition (wimlib; split files via `--ref`), so there is no file size limit or temporary copy |
| An ISO with only one image or with different edition names | If the chosen edition (Home/Pro) has an `EDITIONID`, that one; if not and there is only one image, that image; then it chooses by image name. To choose yourself, use `--index <number>` or `--image-name <name>`. If it cannot choose, it shows the list of contained images and stops |
| An image whose edition is not Home/Pro | The generic installation key is not put in the unattended files (because putting in another edition's key makes the Windows installation fail). It is installed with whatever key/edition the image contains |
| `autounattend.xml`, `sources\$OEM$` contained in the ISO | Not used. DelayOS does not run the Windows installer (setup.exe) but applies the image directly |
| The ISO's setup environment (Windows PE) was changed to launch **its own installer** (an ISO that swapped out `winpeshl.exe` or changed `Setup\CmdLine` in the registry) | If left alone, that installer would run instead of the DelayOS script and might try to partition the disk itself. DelayOS inspects the boot image in the preparation step, and if it is not the standard shell (a `winpeshl.exe` under 1MB), it replaces `Setup\CmdLine` in the boot image registry in place with `cmd /c d.cmd` (the DelayOS script). If it cannot be replaced, that ISO is **rejected** (the disk is not touched) |
| An image with the first-run screens (OOBE) removed or changed | For all images (including official Microsoft images), the first-run screens are skipped entirely through `SkipMachineOOBE`/`SkipUserOOBE` in the answer file (no stopping at "Why did my PC restart?" in a missing OOBE, and no "Checking for updates" screen during first-time setup). The account is created by the answer file |
| An ISO whose Windows PE lacks the Korean console font (Gulim, `gulim.ttc`) | The progress text on the black screen during installation comes up in English (to avoid Korean showing as empty boxes). A setup environment that only contains Malgun Gothic also falls under this (the console window is drawn in Gulim) |
| Answer files contained **inside** the image (`Windows\Panther\Unattend\`, `Windows\Panther\unattend.xml`, `Windows\System32\Sysprep\unattend.xml`, `C:\unattend.xml`, `Setup\UnattendFile` in the registry) | Windows may read them before DelayOS's answer file, so they are renamed to `*.iso-bak` and **kept alongside**, so that DelayOS's answer file (account `DelayOS`, automatic login, integration helper) is used |
| The image's `SetupComplete.cmd`, `OOBE.cmd`, settings pre-placed in the registry, preinstalled programs | **They work as they are.** The image's own settings and DelayOS's settings are applied together. Exception: the boot options `vsmlaunchtype` and `disableelamdrivers` are removed by `finish.ps1` at the first login. With these options, every switch from DelayOS to Windows stopped at "a system feature that is blocked until reboot is required" (0xc0000189) (2026.11.28 VM test, both with Secure Boot on and off). VBS/memory integrity stays on through the registry setting |
| Images missing PowerShell modules, Defender, activation WMI, etc. | `finish.ps1` and the integration helper pass over failures separately for each step (for example, task registration falls back to `schtasks.exe`). Skipped steps appear in `skipped` of `done.json` and in `delay-winsetup status`. It counts as success if only the integration helper is installed |
| Images without PowerShell itself, or non-64-bit images | Rejected in the preparation step |
| Non-Korean images | It installs. The boot file language and display language follow the image's |

Points to note:

- If **Windows Update, Defender, memory integrity, etc. were removed** from a modified ISO, that state is installed as it is. Anti-cheat (especially Vanguard) may
  refuse such a Windows. DelayOS does not restore what is missing.
- An image that was not generalized with sysprep (an image in which a user already exists) may not finish the unattended installation. In that case, after handing over a few times, DelayOS
  shows "Installation failed" and stays on (`sudo delay-winsetup retry --iso …` or `remove`).
- The Microsoft license does not allow redistribution of modified Windows images. This feature is for **using your own ISO on your own PC**, and
  DelayOS includes or distributes no Windows image.

## Putting a Windows ISO into a personal ISO (do not distribute)

You can put a Windows installation ISO you own into a **personal DelayOS ISO** meant for your own PC only. Then the installer's "Windows game support"
uses that ISO directly and downloads nothing (no internet needed).

> **An ISO made this way must not be distributed.** It contains a Windows image (software of another company), so you must not upload it, share it, attach it to a release, or
> commit it to the repository. The DelayOS repository and the official ISO contain no Windows image; this section only describes how to put one in.

Making it (as root on the PC that built it, with the ISO made by `build.sh`):

```
sudo tools/make-personal-iso.sh --iso out/delayos-YYYY.MM.DD-x86_64.iso \
     --winiso /경로/Windows.iso --out /저장소-밖의-폴더/delayos-YYYY.MM.DD-x86_64-personal.iso
```

- The Windows ISO goes into the live media as `/windows/<file name>`. Everything else (BIOS boot, the UEFI Secure Boot boot path, the volume UUID and label) is
  identical to the original ISO. ISOs over 4GB can also be put in.
- The script **refuses to write the result inside the repository**, and the file name must contain `personal`. `.gitignore` and `build.sh` skip that name.
  When finished, it prints the SHA-256 and a do-not-distribute warning.
- Writing to a USB stick: if the Windows ISO you put in is **smaller than 4GB**, Rufus's "ISO image mode" (copying files to FAT32), "DD image mode", balenaEtcher and `dd` all work.
  This is because all files of the DelayOS ISO itself are under 4GB ("Making a USB stick" in [secure-boot.md](secure-boot.md)).
  If you put in a **Windows ISO of 4GB or more** (such as Microsoft's original Windows 11 ISO), it cannot be held in FAT32, so you must write it as an image (Rufus DD mode, balenaEtcher, `dd`).
  The script tells you which case applies when it finishes.
- Even on a USB stick made by file copying (FAT32), the installer finds `\windows\*.iso` on the USB stick in the same way.

At installation:

- When the installer opens, `delay-winsetup probe` looks for `/windows/*.iso` on the live media. If the live system was copied to RAM (copytoram) and the media
  was detached, it reattaches the media read-only and looks. **Do not remove the USB stick until the installation is finished.**
- In the "Windows games" step, the ISO field is **prefilled** with that file and the "Use the Windows ISO on the USB stick" button (USB에 들어 있는 Windows ISO 사용) is selected.
  You only need to turn on "Install Windows game support". Press the button again to clear the field and it downloads from Microsoft as usual.
- What follows is the same as "Using your own Windows ISO" above: if it matches the SHA-256 Microsoft publishes, it is verified as an official file; if not,
  it leaves a warning that the ISO is unverified, uses it as is, and skips the gaming cleanup (it can be turned on with "Apply gaming cleanup to unverified ISOs too").
- When retrying later on the installed system (`delay-winsetup retry`), it does not look for the media's ISO automatically. Plug in the USB stick and specify it with `--iso <path>`.

## Secure Boot

Secure Boot is a single firmware setting for the whole PC. You have to turn it on to play Valorant, and when it is on, DelayOS also has to boot with a signed bootloader and kernel.

- **A Secure Boot-capable build** (when the DelayOS general signing key was present when the ISO was made): the installer configures booting in the order Microsoft-signed shim →
  GRUB signed with the DelayOS general key → signed `linux-delayos`. The MOK enrollment of the DelayOS general CA is requested
  **after the automatic Windows installation is completely finished** (if requested during installation, a 10-second screen would pass by while nobody is there).
  When the Windows preparation is finished and you log in to DelayOS, a guide window appears, and **the next time you restart the PC**
  a **blue screen (MOK management, in English)** appears once:
  `Enroll MOK` → `Continue` → `Yes` → enter the password **`delayos`** → `Reboot`. (You have to press any key within 10 seconds. If you missed it,
  run `sudo delay-winsetup sb-setup` and restart.) Then turn on Secure Boot in the BIOS. If you turn on Secure Boot before enrolling, DelayOS
  does not start. After it is on:
  - Only `linux-delayos` boots. The fallback kernel `linux-lts` and kernels you installed yourself have no signature and do not boot, so they are hidden from the boot menu (they come back when you turn Secure Boot off).
  - Unsigned modules (NVIDIA DKMS, etc.) load as before (the normal kernel does not enforce lockdown mode).
- **A build without Secure Boot support**: the installer says "Build without Secure Boot support" (Secure Boot 미지원 빌드). It installs, but if you turn Secure Boot on, DelayOS
  does not boot, so you have to use it with Secure Boot off, and then **Valorant refuses to run on Windows 11** (Vanguard errors VAN9001/9003, etc.).
  League of Legends, Fortnite, PUBG and others mostly run without Secure Boot.
- The DelayOS **installation USB is signed with the same key and boots with Secure Boot on** ([secure-boot.md](secure-boot.md)). If, at the first boot from the USB stick, you choose `Enroll key from disk` on the blue screen → enroll the DelayOS key with `delayos-general-ca.cer`, then on that PC you do not need to repeat the MOK enrollment above (password `delayos`), and there is nothing to do in the BIOS after installation. If you installed with Secure Boot off, follow the order above (enroll → turn on in the BIOS).

**Relation to EAC Linux v2 (anti-cheat mode, `docs/en/eac-linux-v2.md`):** the general key is a **different CA** from the anti-cheat key. This is to keep the promise that the anti-cheat key signs only
`linux-delayos-eac`, which has lockdown mode enforced. In return, because of Epic's rule that "all enrolled MOKs must be well-known keys",
while the general CA is in the MOK, the Linux-side EAC v2 conditions cannot be met (`delay-eac status` shows an unknown MOK).
To play EAC v2 games on Linux, remove the general CA with `sudo mokutil --delete /usr/share/delayos/secureboot/general/delayos-general-ca.cer` and
boot only with the anti-cheat entry. On a PC with the invisible Windows, playing EAC games in Windows is simpler.

## Safety measures and what to do on failure

- Only the disk that holds the DelayOS root partition is used, and only the space just split off from that partition. Other disks and existing partitions are not touched.
  Later steps proceed only if both the partition GUIDs and names (`DelayOS-WinSetup`, `DelayOS-Windows`) match.
- The Windows PE side script formats only the one volume that has a marker file with this installation's random ID, and writes boot files only to the EFI partition with the same ID.
  If the image is already applied (the usual case: applied with wimlib during the DelayOS installation), it does not format and only writes the answer file and boot files.
  The Windows installer's disk selection feature is not used.
- DelayOS stays first in the boot order (DelayOS adds the Windows boot entry at the very end). Every time the PC restarts during installation, DelayOS's
  `delay-winsetup-finalize.service` sets "Windows for the next boot only" (`BootNext`, same method as the Windows switch) before the login screen appears and
  restarts right away. This hand-over is done at most 6 times, so if Windows cannot finish, **DelayOS stays on and stops.**
- On failure, a notification appears at DelayOS login. DelayOS itself is fine.
  - Retry: `sudo delay-winsetup retry` (if needed `--iso /경로/Win11.iso`, `--edition pro`, `--index N`, `--image-name name`, `--cleanup on|off`) and then restart
  - Remove and give the space back: `sudo delay-winsetup remove`
  - Status: `delay-winsetup status` / preview (changes nothing): `sudo delay-winsetup --dry-run retry`
- If you are stuck on a Windows screen and it does not return to DelayOS, power off with the power button and turn it on again. Within a few attempts DelayOS comes up.
  If only Windows still starts, choose "DelayOS" with the boot menu key (F8/F11/F12, etc.) when powering on.
- Logs: `/var/log/delayos-winsetup.log`, `EFI/DelayOS/winsetup/` on the EFI partition (`winsetup.log`, `winpe.log`, `finish.log`, `done.json`),
  and on the Windows side `C:\ProgramData\DelayOS\winsetup\*.log`.

## Components

| Path | Role |
|---|---|
| `/usr/local/bin/delay-winsetup` | All the logic (Python standard library). `probe`, `parts`, `prefetchd` (download/apply during installation), `stage`, `finalize`, `background`, `retry`, `remove`, `status`, `sb-setup`, `--dry-run` |
| `/etc/calamares/branding/delayos/wingames.qml`, `modules/wingames.conf` | Installer page (`notesqml@wingames`) |
| `/usr/lib/calamares/modules/delayos_winparts`, `delayos_winsetup` | Installation steps (right after partitioning / right after the bootloader) |
| `/usr/share/delayos/winsetup/` | Windows-side files: `install.cmd.in` (Windows PE), `unattend.xml.in`, `specialize.cmd`, `finish.ps1`, `cleanup.ps1` (gaming cleanup), `cleanup-undo.cmd`, `winpeshl.ini`, etc. |
| `/etc/systemd/system/delay-winsetup-finalize.service` | At boot: hand over to Windows if installation is in progress, finish up if it is done, otherwise treat it as a failure |
| `/usr/lib/udev/rules.d/61-delayos-winsetup.rules` | Hides the Windows partition from the file explorer (`UDISKS_IGNORE`) |
| `/etc/delayos/winsetup.conf` | State (`STATE=pending|done|failed|removed`) and partition GUIDs |
| `packages/delayos-sb-general`, `tools/make-delayos-general-key.sh` | General key for Secure Boot and signed GRUB/kernel (build side) |

Note on partition attributes: the GPT "hidden/no drive letter" attributes (bits 62, 63) are **not set** on the Windows partition. Windows interprets these attributes itself, and
if they are set on the boot volume, Windows cannot mount its own C: drive. Hiding in DelayOS is done with the udev rule and
by turning off os-prober (`GRUB_DISABLE_OS_PROBER=true`).
