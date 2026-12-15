# 하는 일: 네이티브 Delay Shell(QML/JS 엔진 없음)을 빌드해요. 모듈 목록은 여기 한 곳에만 있고,
#          각 모듈 폴더(src/<모듈>/meson.build)는 그 모듈을 맡은 세션만 고쳐요 (shell-native-split.md).
# 부르는 곳: packages/delayos-shell-native/PKGBUILD (meson setup / meson compile).
project('delay-shell-native', 'cpp', 'c',
  version: '0.1.0',
  license: 'GPL-2.0-or-later',
  meson_version: '>= 1.3',
  default_options: ['cpp_std=c++20', 'buildtype=release', 'optimization=2', 'b_lto=true',
                    'b_ndebug=true', 'warning_level=2', 'strip=true', 'cpp_eh=none', 'cpp_rtti=false'])

fs = import('fs')
cxx = meson.get_compiler('cpp')
# baseline x86-64-v2; the [delayos-v3] repo build passes -Dmarch=x86-64-v3
add_project_arguments('-march=' + get_option('march'), '-fno-plt', '-fvisibility=hidden',
  '-ffunction-sections', '-fdata-sections', language: ['c', 'cpp'])
add_project_link_arguments('-Wl,--gc-sections', '-Wl,-O1', '-Wl,--as-needed', '-Wl,-z,now', language: ['c', 'cpp'])

wayland_client = dependency('wayland-client')
wayland_scanner = find_program(dependency('wayland-scanner', native: true).get_variable('wayland_scanner'))
deps = [
  wayland_client,
  dependency('xkbcommon'),
  dependency('pixman-1'),
  dependency('freetype2'),
  dependency('harfbuzz'),
  dependency('fontconfig'),
  dependency('fribidi'),
  dependency('libsystemd'),
  dependency('libpng'),
  cxx.find_library('m'),
]

# ---- Wayland protocols (client code generated at build time from the system XML)
wp_dir = dependency('wayland-protocols').get_variable('pkgdatadir')
wlr_dir = dependency('wlr-protocols').get_variable('pkgdatadir')
plasma_dir = '/usr/share/plasma-wayland-protocols'   # ships only a CMake config, no .pc
protocols = [
  wp_dir / 'stable/xdg-shell/xdg-shell.xml',
  wp_dir / 'stable/viewporter/viewporter.xml',
  wp_dir / 'staging/fractional-scale/fractional-scale-v1.xml',
  wp_dir / 'unstable/text-input/text-input-unstable-v3.xml',
  wp_dir / 'staging/cursor-shape/cursor-shape-v1.xml',
  wp_dir / 'unstable/tablet/tablet-unstable-v2.xml',   # cursor-shape-v1 refers to it
  wp_dir / 'unstable/xdg-output/xdg-output-unstable-v1.xml',
  wp_dir / 'staging/ext-data-control/ext-data-control-v1.xml',
  wlr_dir / 'unstable/wlr-layer-shell-unstable-v1.xml',
  wlr_dir / 'unstable/wlr-data-control-unstable-v1.xml',
  plasma_dir / 'plasma-window-management.xml',
  plasma_dir / 'blur.xml',
  plasma_dir / 'shadow.xml',                         # PW-02: KWin draws the popup shadow
  wp_dir / 'staging/xdg-activation/xdg-activation-v1.xml',   # AL-01: launched apps get the focus
  wp_dir / 'unstable/xdg-decoration/xdg-decoration-unstable-v1.xml',   # libdelayui: the KWin title bar on app windows
  wp_dir / 'unstable/keyboard-shortcuts-inhibit/keyboard-shortcuts-inhibit-unstable-v1.xml',   # M17: a full-screen editor gets Alt+F4 itself
]
# the interfaces live in libdelayui (public-code: exported), the shell uses its headers
proto_c = []
proto_h = []
foreach xml : protocols
  name = fs.stem(xml)
  proto_c += custom_target(name + '-c', input: xml, output: name + '-protocol.c',
    command: [wayland_scanner, 'public-code', '@INPUT@', '@OUTPUT@'])
  proto_h += custom_target(name + '-h', input: xml, output: name + '-client-protocol.h',
    command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
endforeach

# line glyphs: the same table the QML shell draws (org/delayos/shell/glyphs.js), converted at build time
# outside files: external/ (copied in by repo-build.sh from external.list, for the clean chroot), else the repository
root_dir = fs.is_dir('external/profile') ? meson.project_source_root() / 'external' : meson.project_source_root() / '../..'
glyphs_js = get_option('glyphs_js')
if glyphs_js == ''
  glyphs_js = root_dir / 'profile/airootfs/usr/lib/qt6/qml/org/delayos/shell/glyphs.js'
endif
icons_js = root_dir / 'profile/airootfs/usr/lib/qt6/qml/DelayShell/icons.js'
glyph_table = custom_target('glyph-table', input: [glyphs_js, icons_js], output: ['glyph-table.inc', 'icon-table.inc'],
  command: [find_program('python3'), files('tools/glyphs2cpp.py'), '@INPUT0@', '@OUTPUT0@', '@INPUT1@', '@OUTPUT1@'])
# DelayUI/icons.js: the line icons of the QML apps (TIcon), for libdelayui apps (glyph::Set::UI)
ui_icons_js = root_dir / 'profile/airootfs/usr/lib/qt6/qml/DelayUI/icons.js'
ui_icon_table = custom_target('ui-icon-table', input: ui_icons_js, output: 'ui-icon-table.inc',
  command: [find_program('python3'), files('tools/glyphs2cpp.py'), '@INPUT@', '@OUTPUT@'])

inc = include_directories('src')
src = []
lib_src = []   # libdelayui: core/wl/gfx/ui toolkit shared with the native apps
# Every module of the shell. A session adds files only inside its own folder; a folder without
# meson.build is skipped, so the list never has to change when a module starts.
modules = ['core', 'wl', 'gfx', 'ui', 'bus', 'bar',
           'start', 'search',                                  # S2
           'power', 'notify', 'tray', 'media', 'session',      # S3
           'game', 'settings', 'monitor', 'desktop']           # S4
foreach m : modules
  if fs.exists('src' / m / 'meson.build')
    subdir('src' / m)
  endif
endforeach

localedir_arg = '-DLOCALEDIR="' + get_option('prefix') / get_option('localedir') + '"'

# libdelayui: the toolkit (Wayland windows and layer surfaces, renderer, text, icons, theme, widgets). The shell
# and the native apps link it, so its code pages are shared between them (notes/libdelayui.md).
libdelayui = shared_library('delayui', lib_src, proto_c, proto_h, glyph_table, ui_icon_table,
  include_directories: inc, dependencies: deps, install: true,
  version: '0.3.0', soversion: '0.3', gnu_symbol_visibility: 'default',
  cpp_args: [localedir_arg, '-fvisibility=default'], c_args: ['-fvisibility=default'])
delayui_dep = declare_dependency(link_with: libdelayui, include_directories: inc, dependencies: deps, sources: proto_h)

executable('delay-shell-native', src, proto_h,
  dependencies: delayui_dep, install: true, cpp_args: [localedir_arg])

executable('delay-shell-popup', 'src/bus/popup-client.c',
  dependencies: dependency('libsystemd'), install: true,
  install_dir: get_option('libexecdir') / 'delayos')

executable('delay-vm-display-wait', 'src/core/vm-display-wait.c',
  install: true, install_dir: get_option('libexecdir') / 'delayos')

# render test: draws mixed-script text and glyphs into a PNG without Wayland (tests/README)
executable('delay-shell-native-textshot', 'tests/textshot.cpp',
  dependencies: delayui_dep, install: true,
  install_dir: get_option('libexecdir') / 'delayos',
  cpp_args: ['-DLOCALEDIR="' + get_option('prefix') / get_option('localedir') + '"'])

# libdelayui for apps: headers (include <delayui/ui/window.h> …), pkg-config "delayui", and the widget demo
install_headers('src/core/loop.h', 'src/core/log.h', 'src/core/i18n.h', 'src/core/config.h', 'src/core/launch.h',
  'src/core/signal.h', 'src/core/dbus.h', 'src/core/proc.h', subdir: 'delayui/core')
install_headers('src/wl/wl.h', subdir: 'delayui/wl')
install_headers('src/gfx/canvas.h', 'src/gfx/text.h', 'src/gfx/image.h', 'src/gfx/glyphs.h', 'src/gfx/picture.h', subdir: 'delayui/gfx')
install_headers('src/ui/surface.h', 'src/ui/theme.h', 'src/ui/widget.h', 'src/ui/window.h', 'src/ui/controls.h',
  'src/ui/edit.h', 'src/ui/app.h', 'src/ui/portal.h', subdir: 'delayui/ui')
import('pkgconfig').generate(libdelayui, name: 'delayui', filebase: 'delayui',
  description: 'DelayOS native app toolkit (windows, text, icons, theme, widgets)',
  subdirs: 'delayui', requires: ['wayland-client', 'xkbcommon', 'pixman-1', 'libsystemd'],
  # the library has no RTTI: an app class that derives from a library class must not want its typeinfo
  extra_cflags: ['-fno-rtti'])
executable('delayui-demo', 'tests/delayui-demo.cpp', dependencies: delayui_dep, install: true,
  install_dir: get_option('libexecdir') / 'delayos')

# translations: one .po per module and language (po/<lang>/<module>.po), merged into one catalog
msgfmt = find_program('msgfmt')
msgcat = find_program('msgcat')
subdir('po/ko')
# the other 19 languages: English msgid -> the Korean text of po/ko -> that language, from the same
# tables as the QML shell (usr/share/delayos/i18n/<lang>.json), built by S4's tr-catalog.py
i18n_json = get_option('i18n_json')
if i18n_json == ''
  i18n_json = root_dir / 'profile/airootfs/usr/share/delayos/i18n'
endif
if fs.exists('src/settings/tr-catalog.py')
  foreach lang : ['ar', 'de', 'es', 'fr', 'hi', 'id', 'it', 'ja', 'nl', 'pl', 'pt_BR', 'ru', 'th', 'tr', 'uk', 'vi', 'zh_CN', 'zh_TW']
    json = i18n_json / lang.replace('_', '-') + '.json'
    if fs.exists(json)
      subdir('po' / lang)   # one folder per language: every catalog is called delay-shell-native.mo
    endif
  endforeach
endif

install_data('data/delay-shell-native.service', install_dir: get_option('prefix') / 'lib/systemd/user')
install_data('data/60-delay-shell-native.conf', install_dir: get_option('prefix') / 'lib/systemd/user/plasma-plasmashell.service.d')
install_data('data/delay-shell-switch', install_dir: get_option('bindir'), install_mode: 'rwxr-xr-x')
install_data('data/delay-shell-native-offer', install_dir: get_option('libexecdir') / 'delayos', install_mode: 'rwxr-xr-x')
install_data('data/delay-shell-native-offer.desktop', install_dir: get_option('sysconfdir') / 'xdg/autostart')
# new users (installer, live user) start with the native shell: the switch file comes from /etc/skel
install_data('data/shell-native', install_dir: get_option('sysconfdir') / 'skel/.config/delayos')
install_data('data/skel-delayosrc', install_dir: get_option('sysconfdir') / 'skel/.config', rename: 'delayosrc')
install_symlink('delay-shell-native.service', install_dir: get_option('prefix') / 'lib/systemd/user/plasma-workspace.target.wants',
  pointing_to: '../delay-shell-native.service')
