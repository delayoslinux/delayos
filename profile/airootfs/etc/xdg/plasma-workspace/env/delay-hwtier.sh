if [ -n "$DELAY_STOCK" ]; then return 0; fi  # recovery session: plain KDE
# DelayOS hardware tier (docs/ko/hw-tier.md), sourced by startplasma before KWin and plasmashell start.
# /run/delay/hwtier (potato | low | mid | high, missing = high) is written at boot by delay-hwtier.service.
# low and potato get a config layer above /etc/xdg (KWin effects, KDE animation speed); high and mid are
# untouched, so the look stays the same there. The user's own ~/.config still wins, nothing is written
# to disk. delay-render.sh (software rendering) adds its layer after this one, above it.
_t=high
[ -r /run/delay/hwtier ] && read -r _t < /run/delay/hwtier
case "$_t" in
    potato|low)
        export XDG_CONFIG_DIRS="/usr/share/delayos/tier/$_t/xdg:${XDG_CONFIG_DIRS:-/etc/xdg}" ;;
    *)  _t=high ;;
esac
export DELAY_HWTIER="$_t"
unset _t
