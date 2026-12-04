#!/usr/bin/env bash
# Build the DelayOS recovery environment image (docs/ko/recovery.md). Run as root on Arch.
#   recovery/build-recovery.sh <image-dir>
# Result: <image-dir>/delayos-re/{boot/x86_64/vmlinuz-*,boot/x86_64/initramfs-*.img,x86_64/airootfs.sfs,version}
# build.sh copies that to /usr/share/delayos/recovery/image of the ISO; `delay-deploy recovery`
# installs it on the recovery partition.
#
# Environment:
#   RE_KERNEL       kernel package (default linux-delayos; linux-lts works for a test build)
#   RE_PACMAN_CONF  pacman.conf to install from (default /etc/pacman.conf; build.sh passes the one
#                   with the delayos-local repository, where linux-delayos comes from)
#   RE_WORK         work directory (default /var/tmp/delayos-build/recovery)
#   DELAYOS_RE_REBUILD=1   rebuild even when nothing changed
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(dirname "$HERE")"
IMG="${1:?usage: build-recovery.sh <image-dir>}"
RE_KERNEL="${RE_KERNEL:-linux-delayos}"
RE_PACMAN_CONF="${RE_PACMAN_CONF:-/etc/pacman.conf}"
WORK="${RE_WORK:-/var/tmp/delayos-build/recovery}"
P="$WORK/profile"
TOOLS=(delay-deploy delay-snapshot delay-recovery-ctl)
# the system file check lives with the apps (the installed system runs it too); the menu calls it as delay-sysfiles
SYSFILES=profile/airootfs/usr/share/delayos/apps/common/delay-sysfiles

log()  { printf '\e[1;36m==>\e[0m %s\n' "$*"; }
die()  { printf '\e[1;31m==> ERROR:\e[0m %s\n' "$*" >&2; exit 1; }

[[ $EUID -eq 0 ]] || die "Run as root"
command -v mkarchiso >/dev/null || die "archiso is not installed"
for t in "${TOOLS[@]}"; do [[ -f $REPO/profile/airootfs/usr/local/bin/$t ]] || die "missing profile/airootfs/usr/local/bin/$t"; done
[[ -f $REPO/$SYSFILES ]] || die "missing $SYSFILES"

# Nothing changed since the last build (same sources, same kernel package)? Keep the image.
# The kernel is identified by the package FILE in the local (file://) repositories of the config:
# "pacman -Sp" reads the sync database of the build host, which nobody refreshes, so it kept
# reporting an old linux-delayos and a new kernel never rebuilt the image (the ISO of 2026.11.29
# carried a 7.3.6-1 recovery kernel next to 7.3.6-3; under Secure Boot it then had no signed copy).
kpkg="$(sed -n 's|^[[:space:]]*Server[[:space:]]*=[[:space:]]*file://||p' "$RE_PACMAN_CONF" | while read -r d; do
          for f in "$d/$RE_KERNEL"-[0-9]*.pkg.tar.zst; do if [[ -f $f ]]; then echo "$f"; fi; done; done | sort -V | tail -n1 || true)"
if [[ -n $kpkg ]]; then
  kver="$(basename "$kpkg") $(sha256sum "$kpkg" | cut -d' ' -f1)"
else
  kver="$(pacman --config "$RE_PACMAN_CONF" -Sp --print-format '%n-%v' "$RE_KERNEL" 2>/dev/null | tail -n1 || true)"
  [[ -n $kver ]] || kver="unknown-$(date +%s)"      # unknown kernel: never reuse an old image
fi
stamp="$( { find "$HERE" -type f -print0 | sort -z | xargs -0 sha256sum
            for t in "${TOOLS[@]}"; do sha256sum "$REPO/profile/airootfs/usr/local/bin/$t"; done
            sha256sum "$REPO/$SYSFILES"
            echo "$RE_KERNEL $kver"; } | sed 's/\r$//' | sha256sum | cut -d' ' -f1)"
if [[ ${DELAYOS_RE_REBUILD:-0} != 1 && -f $IMG/delayos-re/.stamp && $(<"$IMG/delayos-re/.stamp") == "$stamp" \
      && -s $IMG/delayos-re/x86_64/airootfs.sfs ]]; then
  log "Recovery environment is up to date ($(<"$IMG/delayos-re/version"))"
  exit 0
fi

# An interrupted pacstrap leaves /proc, /sys (with efivarfs), /dev and /run of THIS machine mounted
# inside the work directory. Deleting through them would wipe device nodes and firmware boot
# entries of the build host: unmount first, never cross file systems, stop if anything is left.
safe_rm() {
  local d m
  for d in "$@"; do
    [[ -e $d ]] || continue
    while read -r m; do
      [[ -n $m ]] && { umount -R "$m" 2>/dev/null || umount -R -l "$m" 2>/dev/null || true; }
    done < <(findmnt -rno TARGET | awk -v p="$d" 'index($0, p "/") == 1' | sort -r)
    if findmnt -rno TARGET | awk -v p="$d" 'index($0, p "/") == 1 { f = 1 } END { exit !f }'; then
      die "$d still has mounted file systems inside (see: findmnt -R). Unmount them or reboot, then run again."
    fi
    rm -rf --one-file-system "$d"
  done
}

log "Assembling the recovery profile (kernel: $RE_KERNEL)"
safe_rm "$P" "$WORK/work" "$WORK/out"
mkdir -p "$P" "$IMG"
cp -a "$HERE/profile/." "$P/"
cp "$RE_PACMAN_CONF" "$P/pacman.conf"
# Diet (round 15, docs/reports/round15-iso.md): the same NoExtract rules as the live image and installed
# systems (no manual pages, documentation, foreign translations, test suites)
DIET_RULES="$REPO/profile/airootfs/etc/pacman.d/delayos-noextract.conf"
if [[ ${DELAYOS_DIET:-1} == 1 && -f $DIET_RULES ]] && ! grep -q '^NoExtract' "$P/pacman.conf"; then
  sed -e 's/\r$//' -e '/^NoExtract[[:space:]]*=/!d' "$DIET_RULES" > "$WORK/re-noextract.conf"
  sed -i "/^\[options\]/r $WORK/re-noextract.conf" "$P/pacman.conf"
  rm -f "$WORK/re-noextract.conf"
fi
for t in "${TOOLS[@]}"; do install -Dm755 "$REPO/profile/airootfs/usr/local/bin/$t" "$P/airootfs/usr/local/bin/$t"; done
install -Dm755 "$REPO/$SYSFILES" "$P/airootfs/usr/local/bin/delay-sysfiles"
# a checkout on Windows may carry CRLF
find "$P" -type f ! -name '*.sfs' -exec sed -i 's/\r$//' {} +
if [[ $RE_KERNEL != linux-delayos ]]; then
  sed -i "s/^linux-delayos\$/$RE_KERNEL/" "$P/packages.x86_64"
  sed "s/linux-delayos/$RE_KERNEL/g" "$P/airootfs/etc/mkinitcpio.d/linux-delayos.preset" > "$P/airootfs/etc/mkinitcpio.d/$RE_KERNEL.preset"
  rm -f "$P/airootfs/etc/mkinitcpio.d/linux-delayos.preset"
fi
# unit links (not kept in git: a Windows checkout has no symlinks)
S="$P/airootfs/etc/systemd/system"
mkdir -p "$S/multi-user.target.wants"
ln -sf /etc/systemd/system/delay-recovery.service "$S/multi-user.target.wants/delay-recovery.service"
ln -sf /dev/null "$S/getty@tty1.service"
# Korean time on the log lines and in the snapshot list (the hardware clock is UTC, as in DelayOS)
ln -sf /usr/share/zoneinfo/Asia/Seoul "$P/airootfs/etc/localtime"
for u in systemd-networkd.service systemd-networkd.socket systemd-resolved.service systemd-timesyncd.service \
         systemd-networkd-wait-online.service systemd-firstboot.service man-db.timer shadow.timer archlinux-keyring-wkd-sync.timer; do
  ln -sf /dev/null "$S/$u"
done
# Start of the recovery environment (docs/ko/system-optimization.md, chapter 14): ldconfig.service rebuilt
# ld.so.cache from every library of the image at every start (ConditionNeedsUpdate is always true on an
# archiso overlay; the cache is already in the image), and systemd-homed, -userdbd and -nsresourced
# serve home directories, user records and namespaces that nothing in it uses.
for u in ldconfig.service systemd-homed.service systemd-homed-activate.service systemd-userdbd.service \
         systemd-userdbd.socket systemd-nsresourced.service systemd-nsresourced.socket; do
  ln -sf /dev/null "$S/$u"
done

# Clock epoch = the real time of the build, never SOURCE_DATE_EPOCH (build.sh has the reason): the recovery
# environment has no time synchronisation, so a date in the future would stay for the whole session
# (snapshot dates, log lines). DELAYOS_CLOCK_EPOCH=<seconds> for a bit-identical rebuild.
ce_now=$(date +%s); ce=${DELAYOS_CLOCK_EPOCH:-$ce_now}
if ! [[ $ce =~ ^[0-9]+$ ]] || (( ce > ce_now )); then ce=$ce_now; fi
if grep -q 'customize_airootfs.sh' "$(command -v mkarchiso)" && [[ ! -e $P/airootfs/root/customize_airootfs.sh ]]; then
  install -d -m750 "$P/airootfs/root"
  # Kernel modules the recovery environment can never use (round 15): it runs with nomodeset on the
  # firmware framebuffer (GPU drivers), has no audio, no Wi-Fi/Bluetooth (wired DHCP only), no cameras/TV
  # cards. Its own initramfs was made before this step and keeps its storage/USB/keyboard modules;
  # depmod rebuilds the module index of what is left.
  cat > "$P/airootfs/root/customize_airootfs.sh" <<EOF
#!/bin/sh
for k in /usr/lib/modules/*/kernel; do
  [ -d "\$k" ] || continue
  for d in drivers/gpu/drm/amd drivers/gpu/drm/radeon drivers/gpu/drm/nouveau drivers/gpu/drm/i915 drivers/gpu/drm/xe \\
           drivers/gpu/drm/nova drivers/gpu/drm/amdxdna drivers/accel sound drivers/media drivers/staging \\
           drivers/net/wireless net/wireless net/mac80211 net/bluetooth drivers/bluetooth drivers/infiniband \\
           drivers/iio drivers/isdn drivers/net/can net/can drivers/net/wwan drivers/net/ieee802154 net/ieee802154; do
    rm -rf "\$k/\$d"
  done
  depmod -a "\$(basename "\$(dirname "\$k")")"
done
touch -m -d @$ce /usr/lib/clock-epoch
exit 0
EOF
fi

log "Building the recovery image (mkarchiso, netboot mode)"
mkarchiso -v -m netboot -w "$WORK/work" -o "$WORK/out" "$P"

src="$WORK/out/delayosre"
k="$(ls "$src"/boot/x86_64/vmlinuz-* | head -n1)"
i="$(ls "$src"/boot/x86_64/initramfs-*.img | head -n1)"
[[ -f $k && -f $i && -f $src/x86_64/airootfs.sfs ]] || die "mkarchiso did not produce kernel, initramfs and airootfs.sfs"
rm -rf "$IMG/delayos-re"
install -d "$IMG/delayos-re/boot/x86_64" "$IMG/delayos-re/x86_64"
install -m644 "$k" "$i" "$IMG/delayos-re/boot/x86_64/"
install -m644 "$src/x86_64/airootfs.sfs" "$IMG/delayos-re/x86_64/airootfs.sfs"
[[ -f $src/pkglist.x86_64.txt ]] && install -m644 "$src/pkglist.x86_64.txt" "$IMG/delayos-re/pkglist.txt"
kv="$(grep -m1 "^$RE_KERNEL " "$src/pkglist.x86_64.txt" 2>/dev/null | cut -d' ' -f2 || true)"
printf '%s (%s %s)\n' "$(date +%Y.%m.%d)" "$RE_KERNEL" "${kv:-?}" > "$IMG/delayos-re/version"
printf '%s\n' "$stamp" > "$IMG/delayos-re/.stamp"
safe_rm "$WORK/work" "$WORK/out"
log "Recovery environment: $(du -sh "$IMG/delayos-re" | cut -f1) in $IMG/delayos-re ($(<"$IMG/delayos-re/version"))"
