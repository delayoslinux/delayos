#!/usr/bin/bash
# Only exercise the isolated THP policy function on files inside a temporary directory.
set -euo pipefail
src=$(dirname "$0")/../profile/airootfs/usr/lib/delayos/delay-hwtier
source <(sed -n '/^small_memory_thp() {$/,/^}$/p' "$src")
S=$(mktemp -d)
trap 'rm -rf -- "$S"' EXIT
dir=$S/kernel/mm/transparent_hugepage
mkdir -p "$dir"
probe() {
  RAM_MB=$1; cmdline=("$2")
  echo "$3" >"$dir/enabled"
  echo 'always defer [defer+madvise] madvise never' >"$dir/defrag"
  small_memory_thp
  [[ $(<"$dir/enabled") == "$4" && $(<"$dir/defrag") == *"$5"* ]]
}
normal='[always] madvise never'
disabled='always madvise [never]'
probe 460 '' "$disabled" "$disabled" '[defer+madvise]'
probe 2048 '' "$normal" madvise defer
[[ $(<"$dir/defrag") == defer ]]
probe 4096 '' "$normal" madvise defer
probe 8192 '' "$normal" "$normal" '[defer+madvise]'
probe 2048 transparent_hugepage=always "$normal" "$normal" '[defer+madvise]'
probe 2048 thp_anon=64K:always "$normal" "$normal" '[defer+madvise]'
probe 0 '' "$normal" "$normal" '[defer+madvise]'
probe 1024 '' "$normal" madvise defer
probe 4097 '' "$normal" "$normal" '[defer+madvise]'
probe 4096 transparent_hugepage=never "$normal" "$normal" '[defer+madvise]'
probe 2048 thp_defrag=never "$normal" "$normal" '[defer+madvise]'
RAM_MB=2048; cmdline=()
echo "$normal" >"$dir/enabled"
echo 'always defer defer+madvise madvise [never]' >"$dir/defrag"
small_memory_thp
[[ $(<"$dir/enabled") == madvise && $(<"$dir/defrag") == *'[never]'* ]]
unlink "$dir/enabled"
small_memory_thp
[[ ! -e $dir/enabled ]]
echo '13 memory policy cases passed'
