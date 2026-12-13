if [ -n "$DELAY_STOCK" ]; then return 0; fi  # recovery session: plain KDE
# DelayOS render profile, sourced by startplasma before KWin and plasmashell start.
# /run/delay/render is written at boot by delay-render-detect.service.
# software = no usable GPU (llvmpipe): a config layer above /etc/xdg turns off what the CPU cannot
# draw smoothly (blur, background contrast, rounded-corner shader). Animations stay: KWin switches
# them off by itself on llvmpipe, KWIN_EFFECTS_FORCE_ANIMATIONS=1 keeps them. The user's own
# ~/.config still wins, nothing is written to disk, and with a GPU this file does nothing.
_r=; [ -r /run/delay/render ] && read -r _r < /run/delay/render   # builtin: no cat process at login
if [ "$_r" = software ]; then
    export DELAY_SOFTWARE_RENDER=1
    export XDG_CONFIG_DIRS="/usr/share/delayos/render-software/xdg:${XDG_CONFIG_DIRS:-/etc/xdg}"
else
    export DELAY_SOFTWARE_RENDER=0
fi
# Animations on in both cases: KWin turns them off by itself whenever it draws with llvmpipe, also on a
# PC that keeps the full look without a GPU (delay-render-detect: 16+ threads); with a GPU it changes nothing.
export KWIN_EFFECTS_FORCE_ANIMATIONS=1
# The full look drawn by a strong CPU: the number of llvmpipe threads delay-render-detect measured as best
# (less CPU for the same frames). Not set with a GPU or in the software profile; a value of the user wins.
if [ -z "$LP_NUM_THREADS" ] && [ -r /run/delay/lp-threads ]; then
    read -r _r < /run/delay/lp-threads
    case $_r in ''|*[!0-9]*) ;; *) export LP_NUM_THREADS="$_r" ;; esac
fi
unset _r
