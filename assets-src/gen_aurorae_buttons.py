#!/usr/bin/env python3
"""DelayOS window buttons (Aurorae themes DelayOS and DelayOS-Light), round 16.

Three separate round buttons (minimize, maximize/restore, close), each a 22 px circle that only
shows on hover: accent-tinted for minimize/maximize, red for close. No shared background.

  python3 gen_aurorae_buttons.py <profile/airootfs/usr/share/aurorae/themes>
"""
import os
import sys

W, H = 26, 22          # button cell (ButtonWidth / ButtonHeight in the rc files)
CX, CY, R = 13, 11, 11
STATES = ['active', 'inactive', 'deactivated', 'hover', 'pressed', 'hover-inactive', 'pressed-inactive']

THEMES = {
    'DelayOS': dict(glyph={'active': '#AEB4C2', 'inactive': '#7C828C', 'deactivated': '#4A4E57'},
                    hover='#4D6BFE', hover_op=0.28, pressed_op=0.45, glyph_hover='#FFFFFF',
                    close='#E5484D', close_pressed='#C33A3F'),
    'DelayOS-Light': dict(glyph={'active': '#4F5563', 'inactive': '#80868F', 'deactivated': '#B8BCC4'},
                          hover='#4D6BFE', hover_op=0.16, pressed_op=0.28, glyph_hover='#15171C',
                          close='#E5484D', close_pressed='#C33A3F'),
}

GLYPHS = {
    'minimize': '<path d="M9 11.5 H17" stroke="{c}" stroke-width="1.4" stroke-linecap="round" fill="none"/>',
    'maximize': '<rect x="9" y="7" width="8" height="8" rx="1.8" stroke="{c}" stroke-width="1.3" fill="none"/>',
    'restore': '<rect x="8.5" y="9" width="7" height="7" rx="1.6" stroke="{c}" stroke-width="1.3" fill="none"/>'
               '<path d="M11 7.2 H16.2 a1.6 1.6 0 0 1 1.6 1.6 V14" stroke="{c}" stroke-width="1.3" '
               'stroke-linecap="round" fill="none"/>',
    'close': '<path d="M9.6 7.6 L16.4 14.4 M16.4 7.6 L9.6 14.4" stroke="{c}" stroke-width="1.4" '
             'stroke-linecap="round" fill="none"/>',
}


def state_svg(theme, button, state):
    t = THEMES[theme]
    circle = ''
    glyph_c = t['glyph'].get(state.split('-')[0] if state not in t['glyph'] else state, t['glyph']['active'])
    if state.startswith('hover') or state.startswith('pressed'):
        pressed = state.startswith('pressed')
        if button == 'close':
            col, op = (t['close_pressed'] if pressed else t['close']), 1.0
            glyph_c = '#FFFFFF'
        else:
            col, op = t['hover'], (t['pressed_op'] if pressed else t['hover_op'])
            glyph_c = t['glyph_hover']
        circle = '<circle cx="%d" cy="%d" r="%d" fill="%s" fill-opacity="%.2f"/>' % (CX, CY, R, col, op)
    if state == 'inactive':
        glyph_c = t['glyph']['inactive']
    elif state == 'deactivated':
        glyph_c = t['glyph']['deactivated']
    # transparent hit area so the whole cell is the element's size
    bg = '<rect width="%d" height="%d" fill="#000000" fill-opacity="0"/>' % (W, H)
    return bg + circle + GLYPHS[button].format(c=glyph_c)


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
