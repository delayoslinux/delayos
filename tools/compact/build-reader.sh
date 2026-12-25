#!/usr/bin/env bash
set -euo pipefail
src=$(cd "$(dirname "$0")" && pwd)
dest=${1:?specify a new binary path}
[[ ! -e $dest && ! -L $dest ]]
g++ -O3 -I/usr/include/fuse3 -std=c++20 -Wall -Wextra -Werror -D_FILE_OFFSET_BITS=64 \
    "$src/delay-media.cpp" -o "$dest" -lfuse3 -llzma -lzstd
strip "$dest"