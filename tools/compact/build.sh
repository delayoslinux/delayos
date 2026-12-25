#!/usr/bin/env bash
# Build one full compact 7.4 image from an already staged DelayOS root.
set -euo pipefail
umask 022
if (( $# != 6 )); then
    echo "usage: $0 STAGE SEED.iso ESP.img NEW_WORK_DIR YYYY-MM-DD ko|global" >&2
    exit 2
fi
src=$(cd "$(dirname "$0")" && pwd)
STAGE=$(realpath -e "$1")
SEED=$(realpath -e "$2")
ESP=$(realpath -e "$3")
ISO_DATE=$5
FLAVOR=$6
TRIAL=payload
export STAGE SEED ESP ISO_DATE FLAVOR TRIAL
[[ $FLAVOR = ko || $FLAVOR = global ]]
[[ $(date -u -d "$ISO_DATE" +%F) = "$ISO_DATE" ]]
[[ -s $SEED && -s $ESP && ! -e $4 ]]
if [[ -n ${BOOT_FILES:-} ]]; then
    BOOT_FILES=$(realpath -e "$BOOT_FILES")
    export BOOT_FILES
fi
for f in live-raw.sfs live.pf re-raw.sfs re.pf boot/{initramfs-linux-delayos.img,vmlinuz-linux-delayos} \
         recovery/boot/x86_64/{initramfs-linux-delayos.img,kernel.sha256} pkgs/{install.list,delayos-medium.db}; do
    [[ -s $STAGE/$f ]] || { echo "Missing staging file $f" >&2; exit 1; }
done
# Settings > About shows tree/var/lib/delay/image-version as the version of the ISO the PC was installed
# from. A tree staged on an earlier day would give this medium that day's version (the 2026.12.24 media
# said "ISO 2026.12.18"), and bug reports would name the wrong image.
iv=$(cat "$STAGE/tree/var/lib/delay/image-version" 2>/dev/null || :)
if [[ $iv != "${ISO_DATE//-/.}" ]]; then
    echo "tree/var/lib/delay/image-version says '$iv' but this medium is ${ISO_DATE//-/.}:" \
         "write the new version there, then make live-raw.sfs and live.pf again" >&2
    exit 1
fi
# The root of the writable overlay must not inherit the builder's uid.
python3 -IB - "$STAGE" <<'PY'
from pathlib import Path
from compression import zstd
import sys
p = Path(sys.argv[1])
for name in ('live.pf', 're.pf'):
    with (p / name).open('rb') as stream:
        row = stream.readline(512).split()
    if len(row) != 6 or row[:2] != [b'/', b'D'] or row[4:] != [b'0', b'0'] or int(row[3], 8) & 0o022:
        sys.exit(f'Invalid root ownership or mode in {name}')
PY
python3 -IB "$src/../check-installer-abi.py" "$STAGE/tree"
mkdir -- "$4"
cd -- "$4"
ln -s "$src" src
# Optional: blocks compressed by an earlier build (block.py keys them by content) and the Zstandard levels
# gather.py found. Unchanged data is then not compressed again.
if [[ -n ${COMPACT_CACHE:-} ]]; then
    ln -s "$(realpath -e "$COMPACT_CACHE")" cache
    [[ ! -f ${COMPACT_LEVELS:-} ]] || cp -- "$COMPACT_LEVELS" levels.json
fi
# Isolate all derived files from the input trees and other builds.
bash src/build-reader.sh ./delay-media
python3 -IB src/add-view.py
export JOBS=${JOBS:-4}
export SIZES='{"wine":64,"gecko-mono":64,"fw":64,"fonts":64,"medium":64,"modules":64,"mesa":48,"llvm":64,"lib":12,"bin":10,"qt":12,"data":14,"lib32":24,"image":8,"meta":4,"zst":8}'
python3 -IB src/gather.py
python3 -IB src/block.py
python3 -IB src/assemble.py
bash src/mkiso.sh "$TRIAL" image
read -r hash _ < "$STAGE/recovery/boot/x86_64/kernel.sha256"
# the kernel release of this stage (general/kernel-release comes from the delayos-sb-general of the tree)
krel=$(cat "$STAGE/general/kernel-release")
[[ $krel =~ ^7\.4\.[0-9]+-[0-9]+-delayos$ && -s $STAGE/tree/usr/lib/modules/$krel/vmlinuz ]]
[[ $(sha256sum "$STAGE/tree/usr/lib/modules/$krel/vmlinuz" | cut -d' ' -f1) = "$hash" ]]
TMPDIR="$PWD" python3 -IB "$src/../verify-iso.py" image/*.iso --compact-reader ./delay-media \
    --offline-list "$src/../../profile/packages-medium.x86_64" --live-root "$STAGE/tree" \
    --kernel-sha256 "$hash" --release
(cd image && sha256sum -c SHA256SUMS)