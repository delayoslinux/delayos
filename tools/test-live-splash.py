"""Self-contained checks for the DelayOS splash helper. No real Plymouth / display access."""
import os, subprocess, socket, tempfile
from pathlib import Path
import sys
src=Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]/'profile/airootfs/usr/lib/delayos/delay-splash-handoff'
assert src.is_file()
def check(label, cmdline='quiet splash', live=True, auto=True, native=True, display='wayland', daemon=True, compact=False):
    with tempfile.TemporaryDirectory() as root:
        base=Path(root)
        for item,ok in [('run/archiso',live),('etc/sddm.conf.d/00-live-autologin.conf',auto),('etc/skel/.config/delayos/shell-native',native)]:
            if not ok: continue
            p=base/item
            p.parent.mkdir(parents=True,exist_ok=True)
            if item=='run/archiso':p.mkdir()
            else:p.touch()
        if compact: (base/'run/archiso/media-view').mkdir()
        (base/'cmdline').write_text(cmdline+'\n')
        mock=base/'plymouth'
        mock.write_text('#!/bin/sh\necho "$@" >> "$TRACE"\nif [ "$1" = --ping ]; then exit "$PING";fi\n')
        mock.chmod(0o700)
        trace=base/'trace'
        trace.touch()
        code=src.read_text().replace('/usr/bin/plymouth',str(mock)).replace('/proc/cmdline',str(base/'cmdline'))
        for s in ['/etc/', '/run/', '/tmp/.X11-unix/']:
            code=code.replace(s,str(base)+s)
        code=code.replace('enable -f /usr/lib/bash/sleep sleep 2>/dev/null || :','sleep() { :; }')
        with socket.socket(socket.AF_UNIX,socket.SOCK_STREAM) as sock:
            if display:
                p=base/('run/user/1000/wayland-0' if display=='wayland' else 'tmp/.X11-unix/X0')
                p.parent.mkdir(parents=True,exist_ok=True)
                sock.bind(str(p))
            for arg in (['pre'],[]):
                subprocess.run(['bash','-c',code,'handoff']+arg,check=True,timeout=3,cwd=base,env={'PATH':root+':/usr/bin','TRACE':str(trace),'PING':str(int(not daemon))})
        expected=live and auto and native and 'splash' in cmdline.split() and not {'nomodeset','plymouth.enable=0'}.intersection(cmdline.split())
        calls=trace.read_text().splitlines()
        ops=[x for x in calls if x!='--ping']
        wanted=[] if expected else ['deactivate']
        if daemon:wanted+=['quit --retain-splash' if expected and display else 'quit']
        assert ops==wanted,(label,calls,wanted)
        print(label,'PASS',calls)
check('live-wayland')
check('compact-wayland',compact=True)
check('compact-timeout',compact=True,display=None)
check('live-x11',display='x')
check('installed',live=False)
check('greeter',auto=False)
check('alternate-shell',native=False)
check('safe-mode',cmdline='quiet splash nomodeset')
check('disabled',cmdline='splash plymouth.enable=0')
check('no-splash',cmdline='quiet nosplash')
check('no-daemon',daemon=False)
check('live-timeout',display=None)
check('installed-timeout',live=False,display=None)
