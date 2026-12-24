#!/usr/bin/env python3
"""Render fixtures in memory without a VT, a graphics device or any disk actions."""
import os
from pathlib import Path
import subprocess as sp
import tempfile

here = Path(__file__).resolve().parent
pages = {
    'home': ['--home'],
    'yes': ['--title', 'Reset', '--defaultno', '--yesno', 'Keep files?', '10', '74'],
    'list': ['--title', 'Choose', '--stdout', '--menu', 'Mode', '10', '74', '2',
             '1', 'Keep files', '2', 'Remove everything'],
    'password': ['--title', 'Account', '--insecure', '--stdout', '--passwordbox', 'Password', '9', '74'],
    'inspect': ['--title', '검사', '--msgbox', '완료\nTest', '9', '74'],
}


def render(root, lang, w, h, page):
    prefix = ['--home' if page == 'home' else '--preview', str(w), str(h),
              root / 'usr/share/delayos-re/glyphs']
    data = sp.check_output([root / 'preview', *prefix, *pages[page]],
                           env=dict(os.environ, DELAY_RE_LANG=lang), timeout=15)
    header = f'P6\n{w} {h}\n255\n'.encode()
    assert data.startswith(header) and len(data) == len(header) + w*h*3
    assert len(set(data[len(header):])) > 100
    return data


with tempfile.TemporaryDirectory() as name:
    root = Path(name)
    sp.run(['bash', here / 'build.sh', root], check=True)
    sp.run(['g++', '-std=c++17', '-O2', '-DUI_PREVIEW', '-I/usr/include/libdrm',
            here / 'ui.cpp', '-ldrm', '-o', root / 'preview'], check=True)
    for w, h in [(640, 480), (1024, 768), (1280, 800), (1920, 1080)]:
        for page in pages:
            assert render(root, 'en', w, h, page) != render(root, 'ko', w, h, page)
    unsupported = sp.run([root / 'preview', '--home', '320', '240', root / 'usr/share/delayos-re/glyphs'])
    assert unsupported.returncode == 70
    print('40 recovery previews and text fallback for a small display passed.')
