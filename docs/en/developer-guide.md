# Developer guide (for a first-time contributor)

Read this when you change DelayOS code on your own: where things are, how the common jobs go step by step, how to check a change, and what must not be broken. Korean version: [docs/ko/개발-가이드.md](../ko/개발-가이드.md).

## 1. Know this first

- **DelayOS is a set of settings, apps and themes on top of Arch Linux.** The folder `profile/airootfs/` in the repository is the `/` of an installed PC. `profile/airootfs/usr/bin/delay-settings` becomes `/usr/bin/delay-settings`.
- **Changes are always made in the repository.** Editing a file inside a VM is for trying things out only; the result goes back into the repository.
- **Every file is used twice.** `profile/airootfs` goes into the ISO as it is, and the same files are packed into packages (what updates deliver) as listed in `packages/delayos-*/files.list`. So when you add a file, check section 7.

Words

| Word | Meaning |
|---|---|
| ISO | The one image file written to the install USB stick |
| Live | Booted from the stick, before installing |
| Package | A bundle of files `pacman` installs and updates (`*.pkg.tar.zst`) |
| QML | The language the screens are written in (buttons, text, layout); files end in `.qml` |
| Backend | The Python code that does the work behind a screen |
| Plasmoid | A desktop part such as the taskbar or the Start menu (a KDE Plasma widget) |
| systemd unit | A file that defines a job run at boot or login (`.service`, `.timer`) |
| udev rule | A setting applied when a device appears (`.rules`) |
| Secure Boot | The PC feature that boots only signed boot loaders and kernels |
| Signature | Proof that a file was made by us; making one needs a secret key |
| worktree | A second working folder of the same repository |

## 2. Map of the folders

Top level

| Path | What |
|---|---|
| `build.sh` | Builds the ISO (run on Arch Linux) |
| `build-windows.ps1` | Runs `build.sh` through WSL2 on Windows |
| `profile/airootfs/` | Every file of the installed system |
| `profile/packages.x86_64` | Official-repository packages in the ISO |
| `profile/profiledef.sh` | ISO settings and the list of executable-file permissions |
| `packages/` | DelayOS package definitions (`PKGBUILD`, `files.list`) |
| `kernel/` | Kernel configuration and build (**leave alone**, section 8) |
| `tools/` | Build, repository publishing, translation tables, VM tests |
| `tools/vm/` | Scripts that create and drive VMs on Windows + VMware without a window |
| `docs/ko`, `docs/en` | Documentation |
| `recovery/` | Recovery environment |

The web site (delayos.org) is not in this repository. Its source is the maintainer's local folder `DelayOS-site-upload/site` (on the Desktop), uploaded directly to the Cloudflare Pages project `delayos`. Edit the site there; `tools/site-langs.py <that folder>` keeps its language parts in step.

Inside `profile/airootfs` (feature → files)

| Feature | Where |
|---|---|
| App commands (`delay-settings`, `delay-files`, …) | `usr/bin/delay-*` (start scripts of a few lines) |
| The apps themselves | `usr/share/delayos/apps/<app>/` (`main.py` or `*back.py` = backend, `qml/` = screens) |
| Settings | `apps/settings/qml/pages/*.qml` (pages), `apps/settings/qml/registry.js` (navigation and search index), `apps/settings/sb/*.py` (backends) |
| Store | `apps/store/` |
| Task Manager | `apps/taskmanager/` |
| Files | `apps/files/` |
| Notepad, Calculator, capture tool | `apps/notepad/`, `apps/calc/`, `apps/snip/` |
| Drivers, Android, DelayStrap | `apps/drivers/`, `apps/android/`, `apps/delaystrap/` |
| Code shared by all apps | `apps/common/` (start-up, single instance, pre-started interpreter, icon lookup), `apps/syskit/` (frame of the Settings/Store family) |
| Shared controls and colours | `usr/lib/qt6/qml/DelayUI/` (`Theme.qml` = colours, fonts, radii) |
| Taskbar, Start, Control Center, calendar, … | `usr/share/plasma/plasmoids/org.delayos.*/contents/ui/` |
| Shared shell parts | `usr/lib/qt6/qml/DelayShell/`, `usr/share/delayos/shell/` |
| Lock screen | `usr/share/delayos/lockscreen/` |
| Login screen theme | `usr/share/sddm/themes/delayos/` |
| Jobs run at login | `usr/lib/delayos/delay-session-start` |
| System helper scripts | `usr/lib/delayos/*` (internal), `usr/local/bin/*` (also run by users) |
| Gaming mode | `usr/local/bin/delay-gamemode`, `delay-gamemode-root`, `usr/bin/delay-game` |
| Performance settings | `etc/sysctl.d/`, `usr/lib/sysctl.d/`, `usr/lib/udev/rules.d/`, `etc/tmpfiles.d/` |
| Automatic jobs | `etc/systemd/`, `usr/lib/systemd/` |
| Desktop defaults (KDE) | `etc/xdg/` (all users), `etc/skel/` (copied into a new user's home) |
| Shortcuts | `etc/skel/.config/kglobalshortcutsrc`, `X-KDE-Shortcuts` in the apps' `.desktop` files |
| Installer (Calamares) | `etc/calamares/`, `usr/local/bin/delay-postinstall` |
| Translation (Korean → English table) | `usr/share/delayos/i18n/en.json` |
| Language list | `usr/share/delayos/languages.conf` |

The comment at the top of each file says what it does and who calls it. To find where something is used, search the repository for its name:

```bash
grep -rn "delay-audio-pm" --exclude-dir=.git .
```

## 3. Common jobs

### 3.1 Change a text in an app

1. Search for the text to find the file. Screen texts are in the code in Korean.
   ```bash
   grep -rn "방해 금지" profile/airootfs/usr/share
   ```
2. In `.qml` files the text is inside `qsTr("…")` or `Tr.t("…")`, in `.py` files inside `tr("…")`.
3. Change the English table too: in `profile/airootfs/usr/share/delayos/i18n/en.json` find the old Korean line and change the left side (Korean) and the right side (English). A text without an entry simply shows in Korean; nothing breaks.
4. The rules are in [i18n.md](i18n.md).

### 3.2 Change a colour, font size or corner radius

- All colours of the apps and the shell are in one file, `profile/airootfs/usr/lib/qt6/qml/DelayUI/Theme.qml`. Example: the accent is `property color accent: "#4D6BFE"`.
- Do not write colours into single screens; use the names (`Theme.accent`, `Theme.card`), so dark and light themes stay right.
- `DelayUI/README.md` lists the controls and their properties.

### 3.3 Add an item (one switch row) to Settings

Example: one more switch under System › Notifications.

1. Screen: add a row to `apps/settings/qml/pages/Notifications.qml`. Copying the row next to it is easiest.
   ```qml
   SRow {
       icon: "notifications"; title: qsTr("새 항목 이름"); subtitle: qsTr("한 줄 설명")
       SToggle { checked: pg.n.myKey; onToggled: (on) => { pg.put("myKey", on); win.call("sb.system.set_notify", ["myKey", on]) } }
   }
   ```
2. Backend: `win.call("sb.system.set_notify", …)` calls the function `set_notify` in `apps/settings/sb/system.py`. Add a function there for a new action. Functions run in a worker thread, so the window does not freeze.
3. The reading side: the function the page's `refresh()` calls (here `sb.system.notifications`) must return `myKey`, or the switch does not show the current state.
4. For a new **page**, create the file in `qml/pages/` and add one line to `pages` in `qml/registry.js` (`file` = file name, `title`, `parent`).
5. Changes that need administrator rights go into `usr/lib/delayos/delay-sys-helper` as a new command, called with `pkexec`. That file runs as root: never drop its input checks.

### 3.4 Add or remove something that runs at login

| What | Where |
|---|---|
| DelayOS's own login jobs (restore the performance mode, welcome window, …) | The one file `usr/lib/delayos/delay-session-start`. Each job first tests whether it has anything to do and starts its program only then. Add new jobs the same way |
| KDE autostart entries a new user starts with | `etc/skel/.config/autostart/*.desktop` |
| Autostart for all users | `etc/xdg/autostart/*.desktop` |
| System jobs at boot | `etc/systemd/system/*.service`, `usr/lib/systemd/system/*.service` |
| Apps pinned to the taskbar | `usr/local/bin/delay-shell-layout` |

Every added login job makes login longer. Do not start a program unconditionally; test in the shell (`[[ -e … ]]`) and start it only when needed.

### 3.5 Change a script

1. Read the top comment to see who calls it.
2. At least check the syntax afterwards.
   ```bash
   bash -n profile/airootfs/usr/lib/delayos/delay-session-start    # bash scripts
   sh -n  profile/airootfs/usr/lib/delayos/delay-wifi-pm            # #!/bin/sh scripts
   ```
3. No bash-only syntax (`[[ ]]`, arrays) in scripts that start with `#!/bin/sh`.
4. Copy the file into a VM and run it there (section 4).

### 3.6 Change a system setting (sysctl, udev)

- Base values: `usr/lib/sysctl.d/70-delayos-base.conf`; gaming and latency values: `etc/sysctl.d/99-delay-performance.conf`. The reason is written above each value.
- Before changing one, look it up in [system-optimization.md](system-optimization.md) and [latency.md](latency.md). Many values were set by measurement.

## 4. Checking a change

### 4.1 Quick check (without rebuilding the ISO)

With an installed DelayOS in a VM, copy only the changed files in.

```powershell
# start the VM without a window; only one VM at a time
& "C:\Program Files (x86)\VMware\VMware Workstation\vmrun.exe" -T ws start C:\Users\<name>\DelayOS-vm\test\k1\k1.vmx nogui
# copy a file, run a command
tools\vm\guest.ps1 put -Vmx <path to .vmx> -User test -Src <changed file> -Dst /tmp/file
tools\vm\guest.ps1 sh  -Vmx <path to .vmx> -User test -Cmd "command"
```

- Never put the guest password on a command line. Without `-Pass`, `guest.ps1` reads the environment variable `DELAYOS_VM_PASS` or the file `vm-pass.txt` next to the `.vmx`.
- The screen is reached through VMware's VNC (`tools/vm/vnc.exe shot <port> out.png`).
- After changing app files (`/usr/share/delayos/apps/…`) run `sudo sh /usr/share/delayos/apps/common/delay-cache-build` once in the VM; it rebuilds the precompiled files.
- After changing QML, run `tools/qml-check.py` in the VM to see that every QML file still loads. One missing brace and that app's window does not appear.

### 4.2 Speed

Measure before and after any change that can affect speed. The tool is in the image.

```bash
B=/usr/share/delayos/apps/_bench/uibench.py
python3 $B launch -n 5 -- delay-settings        # start to first frame (ms)
python3 $B idle -t 30 delay-settings plasmashell # CPU, wake-ups and RAM while idle
python3 $B cmd -n 5 -- delay-settings            # wall time of one command
```

Numbers in a VM are noisy: measure before and after alternately, several times, in the same VM, and take the median. Record results as a table in [latency.md](latency.md).

### 4.3 Building the ISO

```powershell
powershell -ExecutionPolicy Bypass -File .\build-windows.ps1      # Windows (WSL2)
```
```bash
sudo ./build.sh                                                    # Arch Linux
```

- Result: `out/delayos-YYYY.MM.DD-global-x86_64.iso` and `.sha256`. `DELAYOS_FLAVOR=ko` builds the Korean ISO.
- On a PC without the signing keys, `DELAYOS_UNSIGNED=1` builds a test ISO only. **Test ISOs are never published.**
- The windowless build VM is described at the top of `tools/vm/build-vm.ps1`.

### 4.4 Through the installation

`tools/vm/testvm.ps1` creates a VM and `tools/vm/autotest.ps1` drives live boot → installation → boot of the installed system. Usage is at the top of each file.

### 4.5 Commit and push

1. `git status`: only the files you meant to change.
2. Syntax checks and the VM check are done.
3. Small commits per area; the message says what changed and why.
   ```bash
   git add <files>
   git commit -m "Settings: … switch on the Notifications page"
   ```
4. Before pushing, put your commits on top of the latest main.
   ```bash
   git fetch origin
   git rebase origin/main
   git push origin HEAD:main
   ```
5. Never commit passwords, tokens or key files. If one slipped in, fix the commit before pushing.

## 5. Build, signing and release

The documents below are the reference for the exact commands; this is the order.

| Step | What | Document |
|---|---|---|
| 1. Packages | `tools/repo-build.sh` builds the packages under `packages/` | [packaging.md](packaging.md) |
| 2. ISO | `build.sh` (or the build VM) | 4.3 above |
| 3. Secure Boot signing | `tools/iso-secureboot.sh` signs boot loader and kernel | [secure-boot.md](secure-boot.md) |
| 4. VM check | Live boot, installation, boot with Secure Boot on | 4.4 above |
| 5. Publish the repository | `tools/repo-update.sh`, `tools/repo-publish.sh` | [packaging.md](packaging.md), [release.md](release.md) |
| 6. Upload the ISO | ISO and `.sha256` to SourceForge and dl.delayos.org; link and hash on the GitHub Release | [release.md](release.md) |

Where the keys are (paths only; their contents are written nowhere)

| Key | Place | Note |
|---|---|---|
| Secure Boot signing keys | `/root/delayos-keys/` on the Linux that builds (made by `tools/make-delayos-general-key.sh`) | `/root` of the build VM is RAM: powering the VM off loses them. Suspend it instead. The CA private key is kept offline |
| Package repository signing key | `/root/delayos-keys/repo/` in the build VM | Only the public keys are committed, in `packages/delayos-keyring/` |
| Publishing tokens | Passed as environment variables for that one run | Never written into a file or script |

**A new key means every installed PC has to enrol the key again.** Keep a backup outside the PC, and never paste key material into the repository, a document or a chat.

## 6. Code with performance numbers attached

Parts of the code were shaped by measurement, and their comments carry the numbers (for example "18–20 ms of every start"). Change such code only like this:

1. Read the comment and [latency.md](latency.md) to see why it is the way it is.
2. Measure before (4.2).
3. Measure again the same way after. Slower: revert.

Take special care with

| File | Why |
|---|---|
| `apps/common/prefork.py` | The pre-started interpreter all apps fork from. One extra thread in it and apps can crash |
| `apps/common/delayapp.py`, `apps/syskit/syskit.py` | The start-up path of every app. A new top-level `import` slows every start; modules needed only after the window is up are written `lazy("module")` |
| The `usr/bin/delay-*` start scripts | Changing the first line `#!/usr/bin/python3 -IS` or the order of `instance`/`prefork` slows "open an app that is already open" |
| `Timer { repeat: true }` in QML | A timer that always runs uses CPU while nothing happens. Make `running` true only while it is needed |
| `subprocess.run` on the window's thread | The window freezes until the command ends. Use a thread or `sys.call(…, callback)` |
| `usr/lib/delayos/delay-session-start` | Runs at every login. Every program it starts delays the login |

## 7. When you add a file

1. **Package list**: find the package it belongs to in `packages/delayos-*/files.list`. Where a whole folder is listed (a line ending in `/`, such as `usr/lib/udev/`) nothing is needed; where files are listed one by one (`usr/lib/delayos/…`, `usr/bin/…`) add a line. A missing line means the file is in the ISO but never arrives through updates.
2. **Permissions**: an executable gets a line `["/path"]="0:0:755"` in `file_permissions` of `profile/profiledef.sh`.
3. **Renamed or removed**: search the whole repository for the old name and fix what still points at it (documents too).
4. **Code that must be compiled** (C, C++): an installed PC has no compiler. Make it a package under `packages/` that compiles at build time (`packages/delayos-desktopmenu` is the example).

## 8. What must not be broken

| What | Why | Rule |
|---|---|---|
| Secure Boot signing (`tools/iso-secureboot*`, `tools/iso-secureboot/grub.cfg`, `packages/delayos-sb-*`) | A mistake stops PCs with Secure Boot from booting | After a change, test live boot and installed boot in a VM with Secure Boot on |
| Signing keys and tokens | Anyone holding them can sign as DelayOS | Not in commits, documents or chats. Do not replace the keys |
| Kernel configuration (`kernel/*/config`), Proton (`packages/proton-delayos`) | Hours to build; game compatibility and anti-cheat depend on them | No change without a plan and measurements |
| Alt+Tab switcher (`[TabBox]` in `etc/xdg/kwinrc`, `/usr/share/kwin/tabbox/`) | Values set by measured delay (the Alt+Tab section of [latency.md](latency.md)) | Measure again after any change |
| Boot options and base packages (`delay-postinstall`, `packages/delayos-settings-base/*.install`) | They take effect on every installed PC at its next boot | Install in a VM and reboot |
| Helpers that run as root (`delay-sys-helper`, `delay-gamemode-root`, `etc/sudoers.d/`, polkit policies) | Without input checks an ordinary user can become administrator | Keep the format checks on everything they accept |
| Opt-in rule | `mitigations=off` and automatic installation of updates only when the user turns them on | Never on by default |
| Code with performance numbers (section 6) | One line changes the start time of every app | Measure before and after, record in [latency.md](latency.md) |
| Other projects' names and settings | DelayOS uses its own names and its own reasons | Do not copy another distribution's files. Code that was taken over is listed in `usr/share/licenses/delayos-settings-base/NOTICE` |

## 9. When you are stuck

- An app window does not appear: run the command in a terminal (`delay-settings`) and read the error. QML errors name the file and line.
- Something does not run after login: `journalctl --user -b` (user jobs), `journalctl -b -p warning` (system warnings).
- Failed jobs: `systemctl --failed`, `systemctl --user --failed`.
- Is a setting in effect: `sysctl <name>`, `systemd-analyze cat-config sysctl.d`.
- Diagnostic bundle: `delay-diag`.
- The topic documents go deeper: [system-optimization.md](system-optimization.md), [latency.md](latency.md), [gaming-performance.md](gaming-performance.md), [packaging.md](packaging.md), [secure-boot.md](secure-boot.md), [recovery.md](recovery.md), [i18n.md](i18n.md).
