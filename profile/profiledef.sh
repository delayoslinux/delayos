#!/usr/bin/env bash
# shellcheck disable=SC2034
# DelayOS archiso profile (based on Arch "releng")

iso_name="delayos"
iso_label="DELAYOS_$(date --date="@${SOURCE_DATE_EPOCH:-$(date +%s)}" +%Y%m)"
iso_publisher="DelayOS"
iso_application="DelayOS Live/Install"
# DELAYOS_ISO_VERSION (build.sh checks it): a second ISO of one day, e.g. 2026.12.06.1, gets its own file name
# and download folder instead of colliding with the one already published; default the build date
iso_version="${DELAYOS_ISO_VERSION:-$(date --date="@${SOURCE_DATE_EPOCH:-$(date +%s)}" +%Y.%m.%d)}"
install_dir="arch"
buildmodes=('iso')
bootmodes=('bios.syslinux'
           'uefi.systemd-boot')
arch="x86_64"
pacman_conf="pacman.conf"
airootfs_image_type="squashfs"
# Round 15 (docs/reports/round15-iso.md): xz with the x86 BCJ filter and a 1 MiB dictionary instead of
# zstd -19. The image is ~10-12 % smaller (ISO size was the goal of this round); it only costs CPU time
# while the LIVE system reads it and while the installer unpacks it once (unsquashfs uses every core).
# The installed system is not affected: it lives on its own file system, not in this image.
# The image must stay under 4 GiB (FAT32 file size limit, Rufus "ISO mode": build.sh checks it).
# DELAYOS_SQUASH=zstd (build.sh environment, default xz): a live image that reads faster. xz decodes at about 100 MB/s per core,
# zstd at about 1 GB/s: every file the live desktop and the installer's unsquashfs touch is cheaper. Measured on the recovery
# image (recovery/profile/profiledef.sh, docs/en/system-optimization.md 14.4): xz 4.3 s -> zstd -19 3.3 s to the menu for +4 % size.
# For this image the size is about +10-12 %: the ISO (2.86 GB at 2026.12.09) stays far below 4 GiB, build.sh checks it.
if [[ ${DELAYOS_SQUASH:-xz} == zstd ]]; then
  airootfs_image_tool_options=('-comp' 'zstd' '-Xcompression-level' '19' '-b' '1M')
else
  # Keep xattrs, duplicate detection and NFS export tables while sharing small file tails.
  airootfs_image_tool_options=('-comp' 'xz' '-Xbcj' 'x86' '-Xdict-size' '1M' '-b' '1M' '-tailends')
fi
bootstrap_tarball_compression=('zstd' '-c' '-T0' '--auto-threads=logical' '--long' '-19')
file_permissions=(
  ["/etc/shadow"]="0:0:400"
  ["/etc/gshadow"]="0:0:400"
  ["/root"]="0:0:750"
  ["/etc/sudoers.d"]="0:0:750"
  ["/etc/sudoers.d/20-delay-gamemode"]="0:0:440"
  ["/usr/local/bin/delay-gamemode"]="0:0:755"
  ["/usr/local/bin/delay-gamemode-root"]="0:0:755"
  ["/usr/local/bin/delay-kprofile"]="0:0:755"
  ["/usr/local/bin/delay-open"]="0:0:755"
  ["/usr/local/bin/delay-android"]="0:0:755"
  ["/usr/local/bin/delay-winx"]="0:0:755"
  ["/usr/local/bin/systemsettings"]="0:0:755"
  ["/usr/local/bin/kcmshell6"]="0:0:755"
  ["/usr/lib/delayos/delay-kcm-route"]="0:0:755"
  ["/usr/lib/delayos/delay-desktop-menu"]="0:0:755"
  ["/usr/lib/delayos/delay-lite-xwayland"]="0:0:755"
  ["/usr/lib/delayos/delay-greeter-kwin"]="0:0:755"
  ["/usr/lib/delayos/delay-winmenu"]="0:0:755"
  ["/usr/local/bin/delay-firstboot"]="0:0:755"
  ["/usr/local/bin/delay-lite-ui"]="0:0:755"
  ["/usr/local/bin/delay-lowmem-session"]="0:0:755"
  ["/usr/local/bin/delay-stock-session"]="0:0:755"
  ["/usr/local/bin/delay-postinstall"]="0:0:755"
  ["/usr/local/bin/delay-eac"]="0:0:755"
  ["/usr/bin/delay-darkmode"]="0:0:755"
  ["/usr/bin/delay-run-in-terminal"]="0:0:755"
  ["/usr/bin/delay-shell"]="0:0:755"
  ["/usr/local/bin/delay-shell-layout"]="0:0:755"
  ["/usr/local/bin/delay-shell-activate"]="0:0:755"
  ["/usr/local/bin/delay-endtask"]="0:0:755"
  ["/usr/local/bin/delay-game-key"]="0:0:755"
  ["/usr/local/bin/delay-screenshot-full"]="0:0:755"
  # DelayOS apps
  ["/usr/bin/delay-notepad"]="0:0:755"
  ["/usr/bin/delayfetch"]="0:0:755"
  ["/usr/bin/delay-calc"]="0:0:755"
  ["/usr/bin/delay-taskmanager"]="0:0:755"
  ["/usr/bin/delay-snip"]="0:0:755"
  ["/usr/bin/delay-files"]="0:0:755"
  ["/usr/bin/delay-terminal"]="0:0:755"
  ["/usr/lib/delayos/delay-wincmd"]="0:0:755"
  ["/usr/bin/delay-settings"]="0:0:755"
  ["/usr/bin/delay-store"]="0:0:755"
  ["/usr/bin/delay-macapps"]="0:0:755"
  ["/usr/bin/delay-welcome"]="0:0:755"
  ["/usr/bin/delay-nobrowser"]="0:0:755"
  ["/usr/bin/delay-drivers"]="0:0:755"
  ["/usr/bin/delay-winengine"]="0:0:755"
  ["/usr/bin/delay-android-apps"]="0:0:755"
  ["/usr/bin/delay-android-app"]="0:0:755"
  ["/usr/bin/delay-linuxapp"]="0:0:755"
  ["/usr/lib/delayos/delay-android-helper"]="0:0:755"
  ["/usr/lib/delayos/delay-android-gpu"]="0:0:755"
  ["/usr/bin/delay-gamecontrols"]="0:0:755"
  ["/usr/bin/delaystrap"]="0:0:755"
  ["/usr/bin/delay-strap"]="0:0:755"
  ["/usr/lib/delayos/delay-sys-helper"]="0:0:755"
  ["/usr/lib/delayos/delay-steam-compat-session"]="0:0:755"
  ["/usr/lib/delayos/delay-welcome-session"]="0:0:755"
  ["/usr/lib/delayos/delay-install-start"]="0:0:755"
  ["/usr/lib/delayos/delay-winboot-cleanup"]="0:0:755"
  # Secure Boot chain + upkeep of an older hidden Windows (delay-winsetup, docs/ko/secure-boot.md)
  ["/usr/local/bin/delay-winsetup"]="0:0:755"
  ["/usr/local/bin/delay-diag"]="0:0:755"
  ["/usr/local/bin/delay-devfiles"]="0:0:755"
  ["/usr/local/bin/makepkg"]="0:0:755"
  # Gaming performance (docs/ko/gaming-performance.md): CPU-optimized packages, GPU drivers, Proton default, benchmark
  # Snapshots, recovery environment, deployment tool (docs/ko/recovery.md)
  ["/usr/local/bin/delay-snapshot"]="0:0:755"
  ["/usr/local/bin/delay-deploy"]="0:0:755"
  ["/usr/local/bin/delay-recovery-ctl"]="0:0:755"
  ["/usr/lib/delayos/delay-recovery-info"]="0:0:755"
  ["/usr/lib/delayos/delay-medium"]="0:0:755"
  ["/usr/lib/delayos/delay-online-setup"]="0:0:755"
  ["/usr/lib/delayos/delay-notify-inhibit"]="0:0:755"
  ["/usr/lib/delayos/delay-update-notify"]="0:0:755"
  ["/usr/lib/delayos/delay-docker-setup"]="0:0:755"
  ["/usr/lib/delayos/delay-aur"]="0:0:755"
  ["/usr/lib/delayos/delay-edition"]="0:0:755"
  ["/etc/grub.d/45_delayos-recovery"]="0:0:755"
  ["/etc/grub.d/46_delayos-nowait"]="0:0:755"
  # Korean boot menu (10_delayos replaces grub's 10_linux, 30_delayos-firmware its 30_uefi-firmware)
  ["/etc/grub.d/10_delayos"]="0:0:755"
  ["/etc/grub.d/30_delayos-firmware"]="0:0:755"
  ["/usr/lib/delayos/delay-grub-ko"]="0:0:755"
  ["/usr/lib/delayos/delay-grub-bios-reinstall"]="0:0:755"
  ["/usr/lib/delayos/delay-splash-handoff"]="0:0:755"
  ["/usr/lib/delayos/delay-nopass-login"]="0:0:755"
  ["/usr/lib/delayos/delay-render-detect"]="0:0:755"
  ["/usr/lib/delayos/delay-desktop-labels"]="0:0:755"
  ["/usr/lib/delayos/delay-logout-nocountdown"]="0:0:755"
  ["/usr/lib/delayos/delay-session-start"]="0:0:755"
  ["/usr/lib/delayos/delay-livelang"]="0:0:755"
  ["/usr/lib/delayos/delay-setlang"]="0:0:755"
  ["/usr/lib/delayos/delay-langpack"]="0:0:755"
  ["/usr/lib/delayos/delay-locale-gen"]="0:0:755"
  ["/usr/lib/delayos/delay-greeter-watch"]="0:0:755"
  ["/usr/lib/delayos/delay-dmiinfo"]="0:0:755"
  # delay-hwtier.service runs it directly (ExecStart): a 644 file fails with 203/EXEC and /run/delay/hwtier is never written
  ["/usr/lib/delayos/delay-hwtier"]="0:0:755"
  ["/usr/share/delayos/apps/common/delay-sysfiles"]="0:0:755"
  ["/usr/lib/delayos/delay-boot-tune"]="0:0:755"
  ["/usr/lib/delayos/delay-initramfs-all"]="0:0:755"
  ["/usr/lib/delayos/delay-wifi-pm"]="0:0:755"
  ["/usr/lib/delayos/delay-vm-autofit"]="0:0:755"
  ["/usr/lib/delayos/delay-display-defaults"]="0:0:755"
  ["/usr/lib/delayos/delay-net-latency"]="0:0:755"
  ["/usr/lib/delayos/delay-pcie-pm"]="0:0:755"
  # round 19: Bluetooth adapter autosuspend by power source; PCI runtime PM on battery (opt-in). udev RUN needs the exec bit
  ["/usr/lib/delayos/delay-power-bt"]="0:0:755"
  ["/usr/lib/delayos/delay-power-pci"]="0:0:755"
  ["/usr/bin/delay-steam-launch"]="0:0:755"
  ["/usr/bin/delay-bench"]="0:0:755"
  ["/usr/lib/delayos/delay-kernel-bench"]="0:0:755"
  ["/usr/lib/delayos/delay-system-bench"]="0:0:755"
  ["/usr/lib/delayos/delay-rtc-windows"]="0:0:755"
  ["/usr/lib/delayos/delay-wine-fonts"]="0:0:755"
  ["/usr/lib/delayos/delay-steam-nocompress"]="0:0:755"
  ["/usr/lib/delayos/delay-steam-launch-wait"]="0:0:755"
  ["/usr/lib/delayos/delay-steam-game-watch"]="0:0:755"
  ["/etc/xdg/Xwayland-session.d/30-delay-x11-helpers"]="0:0:755"
  ["/usr/local/bin/delay-cpu-opt"]="0:0:755"
  ["/usr/local/bin/delay-gpu-setup"]="0:0:755"
  ["/usr/local/bin/delay-latency-test"]="0:0:755"
  ["/usr/lib/delayos/unsquashfs-lowmem"]="0:0:755"
  ["/usr/bin/delay-steam-compat"]="0:0:755"
  ["/usr/bin/delay-game"]="0:0:755"
  ["/usr/bin/delay-game-power"]="0:0:755"
  ["/usr/lib/iw-set-regdomain"]="0:0:755"
  ["/usr/lib/delayos/delay-audio-pm"]="0:0:755"
  ["/usr/lib/systemd/system-generators/delay-zram-swap-generator"]="0:0:755"
  ["/usr/lib/systemd/user-generators/delayos-oomd-generator"]="0:0:755"
  ["/usr/lib/systemd/user-environment-generators/60-delay-vk-icds"]="0:0:755"
)
