#!/usr/bin/env python3
"""DelayOS window buttons (Aurorae themes DelayOS and DelayOS-Light), round 17.

Windows-style caption buttons: three separate 46 x 28 cells (the full title bar height) at the right edge of the title bar
(minimize, maximize/restore, close). Thin glyphs; on hover the whole cell is lightly filled
(close: red with a white glyph). No circles, no grouped pill.

  python3 gen_aurorae_buttons.py <profile/airootfs/usr/share/aurorae/themes>
"""
import os
import sys

W, H = 46, 28          # button cell (ButtonWidth / ButtonHeight in the rc files; the title bar is 28 px)
CX, CY = 23, 14
RC = 18                # window corner radius (DelayUI Theme.rLg, KWin corners)
STATES = ['active', 'inactive', 'deactivated', 'hover', 'pressed', 'hover-inactive', 'pressed-inactive']

THEMES = {
    'DelayOS': dict(glyph={'active': '#F7F7F8', 'inactive': '#8E8E95', 'deactivated': '#505056'},
                    fill='#FFFFFF', hover_op=0.08, pressed_op=0.05, glyph_hover='#F7F7F8',
                    close='#D93F3F', close_pressed='#B83636'),
    'DelayOS-Light': dict(glyph={'active': '#1B1B1F', 'inactive': '#85858C', 'deactivated': '#C2C2C8'},
                          fill='#000000', hover_op=0.06, pressed_op=0.04, glyph_hover='#1B1B1F',
                          close='#D93F3F', close_pressed='#B83636'),
}

# 10 px glyphs centred in the cell, 1 px strokes (crisp at 100 %, Windows-like weight)
GLYPHS = {
    'minimize': '<path d="M18 14.5 H28" stroke="{c}" stroke-width="1" fill="none"/>',
    'maximize': '<rect x="18.5" y="9.5" width="9" height="9" rx="1" stroke="{c}" stroke-width="1" fill="none"/>',
    'restore': '<rect x="18.5" y="11.5" width="7" height="7" rx="1" stroke="{c}" stroke-width="1" fill="none"/>'
               '<path d="M20.5 9.5 H26.5 a1 1 0 0 1 1 1 V16.5" stroke="{c}" stroke-width="1" fill="none"/>',
    'close': '<path d="M18.5 9.5 L27.5 18.5 M27.5 9.5 L18.5 18.5" stroke="{c}" stroke-width="1" '
             'stroke-linecap="round" fill="none"/>',
}


def state_svg(theme, button, state):
    t = THEMES[theme]
    fill = ''
    glyph_c = t['glyph']['active']
    if state.startswith('hover') or state.startswith('pressed'):
        pressed = state.startswith('pressed')
        if button == 'close':
            col, op = (t['close_pressed'] if pressed else t['close']), 1.0
            glyph_c = '#FFFFFF'
        else:
            col, op = t['fill'], (t['pressed_op'] if pressed else t['hover_op'])
            glyph_c = t['glyph_hover']
        if button == "close":
            # the close cell sits in the window's rounded top-right corner (Theme.rLg = 18): its fill follows it
            fill = '<path d="M0 0 H%d A%d %d 0 0 1 %d %d V%d H0 Z" fill="%s" fill-opacity="%.2f"/>' % (W - RC, RC, RC, W, RC, H, col, op)
        else:
            fill = '<rect width="%d" height="%d" fill="%s" fill-opacity="%.2f"/>' % (W, H, col, op)
    if state == 'inactive':
        glyph_c = t['glyph']['inactive']
    elif state == 'deactivated':
        glyph_c = t['glyph']['deactivated']
    # transparent hit area so the whole cell is the element's size
    bg = '<rect width="%d" height="%d" fill="#000000" fill-opacity="0"/>' % (W, H)
    return bg + fill + GLYPHS[button].format(c=glyph_c)


def write(root, theme, button):
    parts = []
    for i, st in enumerate(STATES):
        parts.append('<g id="%s-center" transform="translate(%d 0)">%s</g>' % (st, i * (W + 4), state_svg(theme, button, st)))
    total = len(STATES) * (W + 4)
    svg = ('<?xml version="1.0" encoding="UTF-8"?>\n'
           '<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d">\n%s\n</svg>\n'
           % (total, H, total, H, '\n'.join(parts)))
    with open(os.path.join(root, theme, button + '.svg'), 'w', encoding='utf-8', newline='\n') as f:
        f.write(svg)


def main():
    root = sys.argv[1]
    for theme in THEMES:
        for button in GLYPHS:
            write(root, theme, button)
    print('ok')


if __name__ == '__main__':
    main()
