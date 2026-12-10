#!/bin/bash
# 하는 일: 커널 지연 시간과 스케줄러 성능을 재서 /var/tmp/kbench-<이름>.txt에 적어요 (perf, rt-tests 필요).
# 부르는 곳: 설치된 시스템에서는 delay-system-bench가 /usr/lib/delayos/delay-kernel-bench로 불러요. 소스에서는 sudo tools/kernel-bench.sh로 직접 실행 (두 파일은 같은 내용).
# DelayOS kernel benchmark (round 16): the numbers kernel choices are made from.
#
#   sudo tools/kernel-bench.sh <label> [runs]      -> one line per run in /var/tmp/kbench-<label>.txt
#
# What a game feels, measured on the installed system (needs perf and rt-tests):
#   lat_avg/lat_p99/lat_max  wakeup latency (us) of normal (SCHED_OTHER, nice 0) threads, one per CPU,
#                            every 1 ms, while hackbench keeps every CPU busy: a game's render/input
#                            threads waking up on a loaded desktop
#   msg_s                    perf bench sched messaging (s, lower is better): scheduler throughput
#   pipe_us                  perf bench sched pipe (us per round trip): context-switch cost
#   sys_ns                   perf bench syscall basic (ns per getppid): system call entry/exit cost
# Run it with nothing else running; compare medians of the same label set only on the same machine.
set -u
L=${1:?label}; N=${2:-5}
out=/var/tmp/kbench-$L.txt
cpus=$(nproc)
hdr="label=$L kernel=$(uname -r) scx=$(cat /sys/kernel/sched_ext/state 2>/dev/null || echo -)/$(cat /sys/kernel/sched_ext/root/ops 2>/dev/null || echo -) bore=$(sysctl -n kernel.sched_bore 2>/dev/null || echo -) slice=$(cat /sys/kernel/debug/sched/base_slice_ns 2>/dev/null || echo -)/$(cat /sys/kernel/debug/sched/min_base_slice_ns 2>/dev/null || echo -) preempt=$(grep -o '([a-z]*)' /sys/kernel/debug/sched/preempt 2>/dev/null | tr -d '()' || echo -) cmdline=$(tr ' ' '\n' < /proc/cmdline | grep -E '^(init_on_alloc|preempt|mitigations|nohz)' | tr '\n' ',')"
cyc=$(mktemp) || exit 1; trap 'rm -f "$cyc"' EXIT   # root writes here: no fixed name in the shared /tmp
rm -f "$out"                          # (a link planted at the fixed result name would be followed by tee)
echo "$hdr" | tee "$out"
for i in $(seq "$N"); do
  sync; echo 3 > /proc/sys/vm/drop_caches; sleep 2
  # background load: one hackbench group (40 tasks) for the whole latency run: a busy desktop, not a stress test
  ( end=$((SECONDS + 22)); while (( SECONDS < end )); do perf bench sched messaging -g 1 -l 2000 >/dev/null 2>&1; done ) &
  load=$!
  sleep 1
  cyclictest -q -m --policy=other -t "$cpus" -i 1000 -D 20 -h 20000 > "$cyc" 2>/dev/null
  wait "$load" 2>/dev/null
  # histogram -> avg / p99 / max over all threads
  read -r lavg lp99 lmax < <(awk '
    /^[0-9]/ { us = $1 + 0; for (c = 2; c <= NF; c++) { n[us] += $c; tot += $c; sum += us * $c } }
    /# Max Latencies/ { for (c = 4; c <= NF; c++) if ($c + 0 > mx) mx = $c + 0 }
    END { acc = 0; p = 0; for (us = 0; us <= 20000; us++) { acc += n[us]; if (!p && acc >= tot * 0.99) p = us }
          printf "%.1f %d %d\n", (tot ? sum / tot : 0), p, mx }' "$cyc")
  msg=$(perf bench sched messaging -g 10 -l 1000 2>/dev/null | awk '/Total time/ {print $3}')
  pipe=$(perf bench sched pipe -l 200000 2>/dev/null | awk '/usecs\/op/ {print $1}')
  sysn=$(perf bench syscall basic -l 5000000 2>/dev/null | awk '/usecs\/op/ {printf "%.1f", $1 * 1000}')
  echo "run=$i lat_avg=$lavg lat_p99=$lp99 lat_max=$lmax msg_s=$msg pipe_us=$pipe sys_ns=$sysn" | tee -a "$out"
done
# medians (plain awk + sort: works with mawk too)
line="median"
for key in lat_avg lat_p99 lat_max msg_s pipe_us sys_ns; do
  m=$(grep '^run=' "$out" | tr ' ' '\n' | grep "^$key=" | cut -d= -f2 | sort -g | awk '{ v[NR] = $1 } END { print v[int((NR + 1) / 2)] }')
  line+=" $key=$m"
done
echo "$line" | tee -a "$out"