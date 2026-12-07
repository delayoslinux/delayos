#!/bin/bash
# 하는 일: 빌드 VM 안에서 소스 tar를 풀고 build.sh를 돌려요.
# 부르는 곳: tools/vm/build-vm.ps1 build (VM 안에서 systemd 유닛 "build"로).
# Runs the ISO build inside the build VM with the source tar that the host copied to /root/temuos_linux.tar.
# Started by tools/vm/build-vm.ps1 as the systemd unit "build". Extra environment for build.sh: /root/build.env
# Log: /mnt/work/build.log (+ serial.log on the host). Result: /mnt/work/out/*.iso, exit code in /mnt/work/DONE
exec > >(tee -a /mnt/work/build.log | tee -a /dev/ttyS0) 2>&1
echo "### BUILD-VM: build start $(date)"
rm -rf /mnt/work/build /mnt/work/DONE
mkdir -p /mnt/work/build /mnt/work/out
set -a; [ -f /root/build.env ] && . /root/build.env; set +a
# only the ISO of this flavor is replaced: the Global and the Korean ISO are built one after the other
# and published together (build.sh --flavor); an ISO without a flavor in its name is from an older build
fl=${DELAYOS_FLAVOR:-global}
rm -f /mnt/work/out/delayos-*-"$fl"-x86_64.iso /mnt/work/out/delayos-*-"$fl"-x86_64.iso.sha256 \
      /mnt/work/out/delayos-[0-9][0-9][0-9][0-9].[0-9][0-9].[0-9][0-9]-x86_64.iso /mnt/work/out/delayos-[0-9][0-9][0-9][0-9].[0-9][0-9].[0-9][0-9]-x86_64.iso.sha256
tar -x -C /mnt/work/build -f /root/temuos_linux.tar || exit 1
cd /mnt/work/build/temuos_linux || exit 1
sed -i 's/\r$//' build.sh aur-packages.txt profile/packages.x86_64 profile/packages-medium.x86_64 2>/dev/null
chmod +x build.sh
DELAYOS_REPO_STATE=${DELAYOS_REPO_STATE:-/mnt/work/delayos-repo} WORK=/mnt/work/w OUT=/mnt/work/out ./build.sh
rc=$?
echo "### BUILD-VM: build.sh exit code $rc"
ls -la /mnt/work/out
echo "$rc" > /mnt/work/DONE
sync
