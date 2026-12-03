# DelayOS UI build: shared rules for every work stream

Goal: the desktop must look and behave **exactly** like FlowOS in the videos (spec: `docs/en/ui-spec.md`), with only the branding changed to **DelayOS**. **All user-visible text is Korean** (natural Korean as Windows 11 Korean / One UI would phrase it: 시작, 고정됨, 모든 앱, 추천, 설정, 작업 관리자, 메모장, 계산기, 파일 탐색기, 캡처 도구, 제어 센터 …). Keep English only for proper nouns (Steam, Chrome, Wi-Fi, Bluetooth). Dates and times use the Korean locale where the spec shows a format (e.g. top bar "11월 24일 (화)  03:32").

## Repository

Root: `C:\Users\asdf\AppData\Local\Claude-Data\claude_pzs8sxrjxfjjc\scratch-workspaces\eca75d09-4921-4c81-917a-f45cdf3227f9\5f8d2132-01c9-4763-a8c2-d272eabc722b\scratch-2026-11-25-7047a1\temuos_linux\`
Files that end up in the ISO live under `profile/airootfs/` at their final Linux path (e.g. `profile/airootfs/usr/share/plasma/plasmoids/org.delayos.dock/`).
- Text files: UTF-8 **without BOM**, **LF** line endings (no CR!). Executables: tell the integrator, he adds them to `profile/profiledef.sh` file_permissions.
- Never overwrite a file that an Arch package already ships (pacstrap fails on conflicts). Use new file names, `/etc/xdg/*` config, `/etc/skel/.config/*`, or drop-in dirs.
- Every file under `profile/airootfs/` belongs to one DelayOS package (`packages/delayos-*/files.list`) or to `packages/delayos-live-only.list`; that is how installed systems receive it as an update (`docs/en/packaging.md`). A new file in an existing directory is usually covered already. Check with `bash tools/content-pkgs.sh check` and tell the integrator when it reports your file.
- Do not edit files outside your own area (below). Need a change elsewhere or a new Arch package? Put it in your final report; the integrator applies it.
- Brand: never use FlowOS/Velotic names, logo or artwork. DelayOS logo files: `/usr/share/delayos/logo/delayos.svg` (full colour) and `delayos-symbolic.svg` (made by the theme stream; until they exist, use a placeholder at that path in your test VM only).

## Shared code
- `/usr/lib/qt6/qml/DelayUI/` — `Theme` singleton with all design tokens (colours, radii, fonts, motion). Import `DelayUI` and use `Theme.*` instead of hard-coded values. The **apps-core** stream owns this module and may add reusable controls there (TButton, TCard, TToggle, TField, TSlider, TNavItem, TToast …); other streams may use them but not edit them.
- Apps: Python 3 + **PySide6** + QML (Qt 6.12, Kirigami 6 available). Launcher `/usr/bin/delay-<app>` (small Python script), code in `/usr/share/delayos/apps/<app>/`, desktop file `/usr/share/applications/org.delayos.<App>.desktop` (Name/GenericName/Comment in Korean, Icon=`delayos-<app>`), icons by the theme stream in the `DelayOS` icon theme.
- Performance matters (gaming distro, old PCs): start < 1 s, idle CPU ~0, no polling faster than 1 s unless visible, lazy-load pages, no heavy imports at startup.

## Test VMs (headless; never open windows on the Windows host)
Running live ISO VMs on the VMware NAT; each has a root HTTP agent on port 8000:
| VM | IP | VNC port | Used by |
|---|---|---|---|
| uefi | 192.168.42.132 | 5911 | shell-bar (top bar, dock, decoration, desktop theme) |
| t2 | 192.168.42.134 | 5913 | shell-popups (Start, CC, command bar, notifications …) |
| t3 | 192.168.42.135 | 5914 | apps-core, apps-system, assets (apps only; nobody restarts plasmashell here) |

Tools (PowerShell):
- Run a command as root in the VM: `& C:\Users\asdf\BrookOS-vm\tools\vm.ps1 sh -Ip <ip> -Cmd "<bash>"`
- In the live user's Plasma session: prefix the command with `asuser`, e.g. `asuser plasmashell --replace >/dev/null 2>&1 &`, `asuser qdbus6 …`, `asuser delay-notepad &`.
- Copy a file in/out: `vm.ps1 put -Ip <ip> -Src C:\local -Dst /abs/path`, `vm.ps1 get -Ip <ip> -Src /abs/path -Dst C:\local`. For folders: `tar.exe -cf x.tar -C <dir> .`, put it, `tar -xf` in the VM.
- Screenshot: `& C:\Users\asdf\BrookOS-vm\tools\vnc.exe shot <port> C:\path\shot.png temu1234`, then Read the PNG. The VM screen is 1280×800 (or whatever the guest sets); judge proportions against the 1920×1080 spec.
- Keyboard/mouse: `vnc.exe type <port> "text{enter}{super}{ctrl+alt+t}{wait500}" temu1234`, `vnc.exe click <port> <x> <y> temu1234 [right]`.
- The VM root filesystem is a RAM overlay: changes vanish on reboot; do not reboot. The pacman DB is empty: `pacman -Sy` first if you must install a test dependency (and report it).
- Logs: `asuser journalctl --user -b -n 100`, `journalctl -b -p 4`.
- Reference frames from the videos: `C:\Users\asdf\AppData\Local\Temp\claude\faac1ebfcdbfa908\8ecb1a70-57dd-4709-906b-003f361f46b5\scratchpad\spec-frames\` (+ `zoom\`, `anim\`). Compare your screenshots with them side by side and iterate until they match.

### VM screen size follows the window (delay-vm-autofit)
Under Wayland KWin owns the DRM device, so open-vm-tools (resolutionKMS/resolutionSet) cannot apply the host window size. vmwgfx publishes it as the connector's preferred mode and sends a DRM hotplug uevent, but KWin keeps its current mode. The autostart entry org.delayos.VmAutofit.desktop runs /usr/lib/delayos/delay-vm-autofit (only when systemd-detect-virt says VM): it blocks on a kernel uevent netlink socket (zero CPU idle), and on a drm hotplug switches the output to the new preferred mode with kscreen-doctor (ddCustomMode first when KWin does not list that size, KWin rounds odd widths to a multiple of 8). It acts only when the preferred size changed since it last looked (saved in ~/.local/state/delayos/vm-autofit), so a size picked in Settings > Display stays until the host window is resized again.

## Build VM and test tooling (recreated 2026-11-27, kept in the repository under `tools/vm/`)
The copies in `C:\Users\asdf\BrookOS-vm\tools\` and `...\seed\` are what is used day to day; `tools/vm/` in the repository is the same set without `vnc.exe` and without passwords, so it cannot be lost again.
- Build VM (`brookbuild.vmx`: Arch live ISO + cloud-init seed ISO + 150 GB `work.vmdk`, 12 GB RAM, headless): `tools\build-vm.ps1 create | start | build -Env "DELAYOS_KERNEL_FROM_REPO=1" | status | wait | personal -FromPersonal <old personal ISO> | fetch [-Personal] | stop`. Guest commands: `tools\guest.ps1 sh -Cmd "..."` (vmrun guest operations; the root password is in `BrookOS-vm\vm-pass.txt`). The table of running test VMs above is from the old setup and no longer current.
- A fresh work disk needs no kernel compile and no signing keys: `build.sh` takes `linux-delayos`, `pahole` and the matching `delayos-sb-general` from the published repository (`tools/repo-fetch.sh`) and pulls the repository databases into the empty pool.
- After `build.sh` ran once, the live system of the build VM has a newer kernel package than the kernel it runs: modules that were not loaded before (vfat, exfat) cannot be loaded any more. `usbsim.sh fat32` uses mtools for that reason; for `usbsim.sh ventoy` reboot the build VM first.
- USB stick simulation: in the build VM `bash /root/usbsim.sh fat32|dd|ventoy <iso> <out.img>` (`seed\usbsim.sh`), copy the image out (`guest.ps1 get`), `tools\raw2vmdk.ps1 <img>`, then `tools\testvm.ps1 -Name x -Firmware efi -SecureBoot -Stick <img>.vmdk -Port 59xx -VncPass <pw>`.
- Test VM screen/keyboard: `tools\vnc.exe shot|type|click <port> ... <password>`; in the live session start the HTTP agent with `tools\vm.ps1 boot -Port <port> -VncPass <pw>` and run commands with `vm.ps1 sh -Ip <ip> -Cmd "..."` (`vm.ps1 ip -Vmx <vmx>` prints the address).

## Definition of done for each piece
1. Built at its final path in `profile/airootfs/…`, Korean text, Theme tokens.
2. Deployed to your VM and visually compared with the reference frames (screenshot evidence in your report).
3. No QML warnings/errors in the journal for your component.
4. Report: what was built, file list, packages to add, executables, autostart/config hooks the integrator must wire, known gaps.
