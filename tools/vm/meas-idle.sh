#!/bin/bash
# 하는 일: 테스트 VM에서 대기 RAM, 부팅·로그인·앱 실행 시간을 재요.
# 부르는 곳: 부르는 곳을 찾지 못함 (테스트 VM에서 임시 유닛 kxm.service로 손수 돌린다고 적혀 있어요).
# idle RAM / boot / login / app launch baseline (run by kxm.service after autologin of benchen)
# Usage (test VM, root): create an autologin user (default benchen), run this from a Type=simple unit
# after graphical.target; writes /root/kx/meas-<RAM>M-<time>.txt. Used for docs/reports/round17.md section 6.
U=${MEAS_USER:-benchen}; UID_=$(id -u $U); MEM=$(awk '/MemTotal/{printf "%d", $2/1024}' /proc/meminfo)
mkdir -p /root/kx; O=/root/kx/meas-${MEM}M-$(date +%H%M).txt; exec > $O 2>&1
echo "== $(date) mem=${MEM}M kernel=$(uname -r)"
# wait for the user's plasmashell, then 120 s
for i in $(seq 300); do pgrep -u $U -x plasmashell >/dev/null && break; sleep 1; done
T_SHELL=$(date +%s.%N); echo "plasmashell seen after ${i}s of service start"
sleep 120
echo "== free -m (idle, 2 min after desktop)"; free -m
echo "== PSS total MB: $(for p in /proc/[0-9]*; do awk '/^Pss:/{print $2}' $p/smaps_rollup 2>/dev/null; done | awk '{s+=$1} END{printf "%.0f", s/1024}')"
echo "== PSS by process, top 25 (MB)"
for p in /proc/[0-9]*; do c=$(cat $p/comm 2>/dev/null) || continue; k=$(awk '/^Pss:/{print $2}' $p/smaps_rollup 2>/dev/null); [ -n "$k" ] && echo "$k $c"; done | awk '{a[$2]+=$1} END{for(k in a) printf "%7.1f %s\n", a[k]/1024, k}' | sort -rn | head -25
echo "== process count: $(ls -d /proc/[0-9]* | wc -l)"
echo "== systemd-analyze"; systemd-analyze 2>&1
echo "== blame top 20"; systemd-analyze blame 2>&1 | head -20
echo "== critical-chain"; systemd-analyze critical-chain 2>&1 | head -25
echo "== login -> desktop"
BT=$(awk '/^btime/{print $2}' /proc/stat); S0=$(ps -o lstart= -C startplasma-wayland -u $U | head -1); S0=$(date -d "$S0" +%s)
P0=$(ps -o lstart= -C plasmashell -u $U | head -1); P0=$(date -d "$P0" +%s)
echo "since boot: startplasma $((S0-BT)) s, plasmashell $((P0-BT)) s (1 s resolution); graphical.target in systemd-analyze above"
journalctl -b --user-unit=plasma-plasmashell.service -o short-unix --no-pager 2>/dev/null | head -3
runuser -u $U -- env XDG_RUNTIME_DIR=/run/user/$UID_ systemd-analyze --user 2>&1 | head -2
echo "== disk"; df -B1M / | tail -1; echo "pacman installed size MiB: $(LC_ALL=C pacman -Qi | awk '/^Installed Size/{v=$4; u=$5; if(u=="KiB")v/=1024; else if(u=="GiB")v*=1024; else if(u=="B")v/=1048576; s+=v} END{printf "%.0f", s}')"
echo "packages: $(pacman -Qq | wc -l)"
WL=$(ls /run/user/$UID_ | grep -m1 '^wayland-[0-9]*$')
UE="XDG_RUNTIME_DIR=/run/user/$UID_ WAYLAND_DISPLAY=$WL DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/$UID_/bus QT_QPA_PLATFORM=wayland"
B=/usr/share/delayos/apps/_bench/uibench.py
for app in delay-files delay-settings delay-store delay-taskmanager delay-terminal delay-notepad delay-calc; do
  command -v $app >/dev/null || { echo "$app: missing"; continue; }
  echo "== launch $app warm (prefork default)"; runuser -u $U -- env $UE python3 $B launch -n 5 -- $app 2>&1 | tail -1
  echo "== launch $app cold (caches dropped, DELAY_PREFORK=0)"
  v=""; for r in 1 2 3; do sync; echo 3 > /proc/sys/vm/drop_caches; sleep 2
    x=$(runuser -u $U -- env $UE DELAY_PREFORK=0 python3 $B launch -n 1 -- $app 2>&1 | tail -1); echo "  $x"; done
  sleep 3
done
echo "== start menu toggle (wall time)"; runuser -u $U -- env $UE python3 $B cmd -n 5 -- delay-shell toggle start 2>&1 | tail -1
runuser -u $U -- env $UE delay-shell toggle start >/dev/null 2>&1; true
echo "== free -m after app runs"; free -m
echo "== journal warnings this boot (priority<=4): kernel $(journalctl -b -k -p 4 --no-pager -q | wc -l) lines, userspace:"; journalctl -b -p 4 --no-pager -q _TRANSPORT=journal _TRANSPORT=syslog _TRANSPORT=stdout -o cat | sed -E "s/[0-9]+/N/g" | sort | uniq -c | sort -rn | head -25
echo "== DONE"
