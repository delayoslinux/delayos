#!/usr/bin/env bash
# Proton smoke tests and A/B benchmark for one Proton tree (the redist directory, e.g.
# /usr/share/steam/compatibilitytools.d/proton-delayos or an unpacked build). Run as the desktop user.
#
#   run-smoke.sh smoke <proton-dir> <tests-dir> <label>       winecfg, console 64/32, D3D11 + D3D12 on lavapipe, .NET (wine-mono)
#   run-smoke.sh bench <proton-dir> <tests-dir> <label> [R]   R rounds of the bench64 modes, bench32 crt, D3D11 frames, D3D11/D3D12 draw calls and .NET
#
# The programs run through umu-run (Steam Linux Runtime, as games started outside Steam do) when it is
# installed, else with the proton script directly. Each label gets its own prefix below
# ~/.local/share/delay-proton-test. Vulkan is forced to lavapipe (VK_ICD_FILENAMES), so the D3D results do
# not depend on the GPU and pictures can be compared between builds: <label>-d3d11.ppm, <label>-d3d12.ppm.
# Output: one line per check, "PASS ..." or "FAIL ..."; the exit code is the number of failures.
set -uo pipefail
mode=${1:?smoke|bench}; P=${2:?proton dir}; T=${3:?tests dir}; label=${4:?label}; rounds=${5:-5}
[[ -x $P/proton ]] || { echo "FAIL no proton script in $P"; exit 1; }
base=${XDG_DATA_HOME:-$HOME/.local/share}/delay-proton-test; mkdir -p "$base"
export STEAM_COMPAT_DATA_PATH=$base/pfx-$label WINEDEBUG=-all PROTON_LOG=0
mkdir -p "$STEAM_COMPAT_DATA_PATH"
export STEAM_COMPAT_CLIENT_INSTALL_PATH=${STEAM_COMPAT_CLIENT_INSTALL_PATH:-$base/steam}; mkdir -p "$STEAM_COMPAT_CLIENT_INSTALL_PATH"
lvp=$(ls /usr/share/vulkan/icd.d/lvp_icd*.json 2>/dev/null | head -n1)
[[ -n $lvp ]] && export VK_ICD_FILENAMES=$lvp
fails=0
winpath() { printf 'Z:%s' "$1" | tr / '\\'; }
run() { # exe args... -> stdout of the program
  # Proton starts the program through its steam.exe launcher, which does not pass the Unix stdout on: a test
  # program runs under cmd.exe with its output redirected to a file, which is printed afterwards.
  if [[ $1 == /*.exe ]]; then
    local out=$base/.out-$label; rm -f "$out"
    local cmdline; cmdline="$(winpath "$1")"; shift
    [[ $# -gt 0 ]] && cmdline+=" $*"
    launch 'c:\windows\system32\cmd.exe' /c "$cmdline > $(winpath "$out") 2>&1"
    cat "$out" 2>/dev/null; rm -f "$out"
  else
    launch "$@"
  fi
}
launch() {
  if command -v umu-run >/dev/null; then
    PROTONPATH=$P GAMEID=umu-0 WINEPREFIX=$STEAM_COMPAT_DATA_PATH/pfx timeout 600 umu-run "$@" 2>>"$base/$label.stderr"
  else
    timeout 600 "$P/proton" waitforexitandrun "$@" 2>>"$base/$label.stderr"
  fi
}
check() { # name expected-regex output
  if [[ $3 =~ $2 ]]; then echo "PASS $1: ${3//$'\r'/}"; else echo "FAIL $1: ${3//$'\r'/}"; fails=$((fails + 1)); fi
}

if [[ $mode == smoke ]]; then
  echo "== $label: $(cat "$P/version" 2>/dev/null)  $(grep -E '^(flavor|CFLAGS)=' "$P/delayos-build.txt" 2>/dev/null | tr '\n' ' ')"
  echo "   vulkan: ${VK_ICD_FILENAMES:-system}  runner: $(command -v umu-run || echo proton)"
  o=$(run "$T/console64.exe" 7 | tr -d '\r' | tail -n1); check console64 '^OK 64 [0-9a-f]{8} [0-9a-f]{8} 7$' "$o"
  o=$(run "$T/console32.exe" 7 | tr -d '\r' | tail -n1); check console32 '^OK 32 [0-9a-f]{8} [0-9a-f]{8} 7$' "$o"
  # both builds must compute the same values
  [[ $(run "$T/console64.exe" | tr -d '\r' | tail -n1 | cut -d' ' -f3-4) == $(run "$T/console32.exe" | tr -d '\r' | tail -n1 | cut -d' ' -f3-4) ]] \
    && echo "PASS console 32/64 agree" || { echo "FAIL console 32/64 differ"; fails=$((fails + 1)); }
  o=$(run "$T/d3d11tri.exe" "Z:$base/$label-d3d11.ppm" | tr -d '\r' | tail -n1); check d3d11 '^OK d3d11 ' "$o"
  o=$(run "$T/d3d12tri.exe" "Z:$base/$label-d3d12.ppm" | tr -d '\r' | tail -n1); check d3d12 '^OK d3d12 ' "$o"
  if [[ -f $base/$label-d3d11.ppm && -f $base/$label-d3d12.ppm ]]; then
    cmp -s "$base/$label-d3d11.ppm" "$base/$label-d3d12.ppm" && echo "PASS d3d11/d3d12 pictures identical" \
      || echo "INFO d3d11/d3d12 pictures differ (rasterisation rules may differ by a pixel row: compared against the reference build instead)"
  fi
  if [[ -f $T/dotnet.exe ]]; then
    o=$(run "$T/dotnet.exe" | tr -d '\r' | tail -n1); check dotnet '^OK dotnet [0-9]+ 15000250005 A,B,C,D 5d8386a6fd8f 1[.,]41$' "$o"
  fi
  # winecfg starts, shows its window and is closed again (a crash ends it early with a non-zero code)
  ( run winecfg >/dev/null & echo $! > "$base/winecfg.pid"; wait ) &
  sleep 25
  if pgrep -f 'winecfg.exe' >/dev/null; then echo "PASS winecfg running"; else echo "FAIL winecfg not running"; fails=$((fails + 1)); fi
  pkill -f 'winecfg.exe' 2>/dev/null; sleep 3
  "$P/files/bin/wineserver" -k 2>/dev/null || WINEPREFIX=$STEAM_COMPAT_DATA_PATH/pfx wineserver -k 2>/dev/null || true
  wait 2>/dev/null
  echo "== $label: $fails failure(s)"
  exit $fails
fi

if [[ $mode == bench ]]; then
  run "$T/bench64.exe" child >/dev/null   # prefix creation and first start out of the measurement
  run "$T/d3d11tri.exe" bench 5 >/dev/null
  [[ -f $T/dotnet.exe ]] && run "$T/dotnet.exe" bench 1 >/dev/null
  for r in $(seq 1 "$rounds"); do
    for m in "spawn 200" "file 2000" "pingpong 100000" "mutex 200000" "event 200000" "wfmo 100000" "contend 100000" "heap 20000" "reg 20000" "str 100000" "crt 2000" "gdi 300"; do
      o=$(run "$T/bench64.exe" $m | tr -d '\r' | tail -n1); echo "$label r$r $o"
    done
    o=$(run "$T/d3d11tri.exe" bench 300 | tr -d '\r' | tail -n1); echo "$label r$r $o"
    o=$(run "$T/bench32.exe" crt 2000 | tr -d '\r' | tail -n1); echo "$label r$r 32bit $o"
    o=$(run "$T/d3d11tri.exe" draws 100 3000 | tr -d '\r' | tail -n1); echo "$label r$r $o"
    o=$(run "$T/d3d12tri.exe" draws 100 3000 | tr -d '\r' | tail -n1); echo "$label r$r $o"
    [[ -f $T/dotnet.exe ]] && { o=$(run "$T/dotnet.exe" bench 50 | tr -d '\r' | tail -n1); echo "$label r$r $o"; }
  done
fi
