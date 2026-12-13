if [ -n "$DELAY_STOCK" ]; then return 0; fi  # recovery session: plain KDE
# Low-memory desktop (under ~3 GB RAM): a config layer above /etc/xdg without the GPU-memory effects
# (/usr/share/delayos/lowmem/xdg/kwinrc). /var/lib/delay/lowmem is set or cleared at every boot by
# delay-firstboot, so adding RAM brings the effects back at the next login. Nothing is written to disk here.
if [ -e /var/lib/delay/lowmem ]; then
    export XDG_CONFIG_DIRS="/usr/share/delayos/lowmem/xdg:${XDG_CONFIG_DIRS:-/etc/xdg}"
fi
