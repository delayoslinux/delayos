#!/bin/bash
# 하는 일: 빌드 VM이 처음 부팅될 때 한 번 준비 작업을 해요 (작업 디스크, 빌드 도구).
# 부르는 곳: cloud-init (tools/vm/seed/user-data.template), VM 첫 부팅 때.
# Runs once at boot inside the headless Arch live build VM (started by cloud-init from the CIDATA seed).
# Prepares the machine and stops: builds are started from the host (tools/vm/build-vm.ps1).
# Log: /root/setup.log (+ serial.log on the host). Ready marker: /run/brook-ready
exec > >(tee -a /root/setup.log | tee -a /dev/ttyS0) 2>&1
echo "### BUILD-VM: setup start $(date)"
# The live root is a tmpfs overlay: make room for the build tools (it can swap, see below)
mount -o remount,size=14G /run/archiso/cowspace || true
# Big virtual disk: packages, AUR builds, the ISO work dir, the repository pool (kept between boots)
DISK=/dev/$(lsblk -dno NAME,TYPE | awk '$2=="disk"{print $1; exit}')
echo "work disk: $DISK"
blkid "$DISK" >/dev/null 2>&1 || mkfs.ext4 -q -F -L BROOKWORK "$DISK"
mkdir -p /mnt/work && mount -o noatime "$DISK" /mnt/work || exit 1
mkdir -p /mnt/work/{home,pkgcache,out}
[ -f /mnt/work/swapfile ] || { fallocate -l 16G /mnt/work/swapfile; chmod 600 /mnt/work/swapfile; mkswap /mnt/work/swapfile; }
swapon /mnt/work/swapfile || true
mount --bind /mnt/work/home /home
mount --bind /mnt/work/pkgcache /var/cache/pacman/pkg
# the builder user of build.sh keeps its home (yay cache, kernel packages) on the work disk
if [ -d /home/delaybuilder ] && ! id delaybuilder >/dev/null 2>&1; then
  useradd -d /home/delaybuilder delaybuilder; chown -R delaybuilder:delaybuilder /home/delaybuilder
fi
for _ in $(seq 120); do systemctl is-active --quiet pacman-init.service && break; sleep 2; done
echo 'Server = https://geo.mirror.pkgbuild.com/$repo/os/$arch' > /etc/pacman.d/mirrorlist
echo 'Server = https://mirror.rackspace.com/archlinux/$repo/os/$arch' >> /etc/pacman.d/mirrorlist
sed -i 's/^#\?ParallelDownloads.*/ParallelDownloads = 10/' /etc/pacman.conf
sed -i "s/^#\?MAKEFLAGS=.*/MAKEFLAGS=\"-j$(nproc)\"/" /etc/makepkg.conf
df -h / /mnt/work | tail -2; free -m | sed -n 2,3p
touch /run/brook-ready
echo "### BUILD-VM: setup done $(date)"
