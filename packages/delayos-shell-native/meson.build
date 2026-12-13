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
]
proto_src = []
foreach xml : protocols
  name = fs.stem(xml)
  proto_src += custom_target(name + '-c', input: xml, output: name + '-protocol.c',
    command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
  proto_src += custom_target(name + '-h', input: xml, output: name + '-client-protocol.h',
    command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
endforeach

# line glyphs: the same table the QML shell draws (org/delayos/shell/glyphs.js), converted at build time
glyphs_js = get_option('glyphs_js')
if glyphs_js == ''
  glyphs_js = meson.project_source_root() / '../../profile/airootfs/usr/lib/qt6/qml/org/delayos/shell/glyphs.js'
endif
icons_js = meson.project_source_root() / '../../profile/airootfs/usr/lib/qt6/qml/DelayShell/icons.js'
glyph_table = custom_target('glyph-table', input: [glyphs_js, icons_js], output: ['glyph-table.inc', 'icon-table.inc'],
  command: [find_program('python3'), files('tools/glyphs2cpp.py'), '@INPUT0@', '@OUTPUT0@', '@INPUT1@', '@OUTPUT1@'])

inc = include_directories('src')
src = []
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

executable('delay-shell-native', src, proto_src, glyph_table,
  include_directories: inc, dependencies: deps, install: true,
  cpp_args: ['-DLOCALEDIR="' + get_option('prefix') / get_option('localedir') + '"'])

# render test: draws mixed-script text and glyphs into a PNG without Wayland (tests/README)
executable('delay-shell-native-textshot', 'tests/textshot.cpp', 'src/gfx/canvas.cpp', 'src/gfx/text.cpp',
  'src/gfx/image.cpp', 'src/gfx/glyphs.cpp', 'src/gfx/nanosvg.cpp', 'src/core/i18n.cpp', glyph_table,
  include_directories: inc, dependencies: deps, install: true,
  install_dir: get_option('libexecdir') / 'delayos',
  cpp_args: ['-DLOCALEDIR="' + get_option('prefix') / get_option('localedir') + '"'])

# translations: one .po per module and language (po/<lang>/<module>.po), merged into one catalog
msgfmt = find_program('msgfmt')
msgcat = find_program('msgcat')
subdir('po/ko')
# the other 19 languages: English msgid -> the Korean text of po/ko -> that language, from the same
# tables as the QML shell (usr/share/delayos/i18n/<lang>.json), built by S4's tr-catalog.py
i18n_json = get_option('i18n_json')
if i18n_json == ''
  i18n_json = meson.project_source_root() / '../../profile/airootfs/usr/share/delayos/i18n'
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
install_symlink('delay-shell-native.service', install_dir: get_option('prefix') / 'lib/systemd/user/plasma-workspace.target.wants',
  pointing_to: '../delay-shell-native.service')
