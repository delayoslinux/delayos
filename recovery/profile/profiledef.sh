#!/usr/bin/env bash
# shellcheck disable=SC2034
# DelayOS recovery environment ("DelayOS 복구", docs/ko/recovery.md): a small archiso system that
# build.sh builds in netboot mode (kernel + initramfs + squashfs, no ISO) and puts into the main
# image under /usr/share/delayos/recovery/image. The installer copies it to the hidden recovery
# partition (label DELAYOS-RE); GRUB starts it with archisobasedir=delayos-re.

iso_name="delayos-re"
iso_label="DELAYOS_RE"
iso_publisher="DelayOS"
iso_application="DelayOS Recovery Environment"
iso_version="$(date --date="@${SOURCE_DATE_EPOCH:-$(date +%s)}" +%Y.%m.%d)"
install_dir="delayosre"       # mkarchiso allows [a-z0-9] only; build.sh stores the result as delayos-re/
buildmodes=('netboot')
bootmodes=()
arch="x86_64"
pacman_conf="pacman.conf"
airootfs_image_type="squashfs"
# zstd -19 (docs/ko/system-optimization.md, chapter 14): the menu appeared 7.6 s after the kernel started with xz +
# BCJ; everything the recovery environment runs (systemd, kmscon, dialog, pacman, the repair tools) is read
# from this image, and xz unpacks one 1 MiB block at a time at a fraction of zstd's speed. 333 -> 347 MB
# (+4 %) on a 2 GiB partition; with the unit masks of build-recovery.sh the menu comes at 3.3 s.
airootfs_image_tool_options=('-comp' 'zstd' '-Xcompression-level' '19' '-b' '1M' '-tailends')
file_permissions=(
  ["/etc/shadow"]="0:0:400"
  ["/root"]="0:0:750"
  ["/usr/local/bin/delay-recovery"]="0:0:755"
  ["/usr/local/bin/delay-recovery-session"]="0:0:755"
  ["/usr/local/bin/delay-deploy"]="0:0:755"
  ["/usr/local/bin/delay-snapshot"]="0:0:755"
  ["/usr/local/bin/delay-recovery-ctl"]="0:0:755"
  ["/usr/local/bin/delay-sysfiles"]="0:0:755"
)
