# S2 (search): shared search engine, text field + IME, clipboard history, command bar popup.
# Tables generated at build time from the QML shell / Settings app so both shells say the same thing.
profile_usr = meson.project_source_root() / '../../profile/airootfs/usr'
icons_js = profile_usr / 'lib/qt6/qml/DelayShell/icons.js'
settings_js = profile_usr / 'share/delayos/apps/settings/qml/registry.js'
gen = find_program('python3')
src += custom_target('s2-icons', input: icons_js, output: 'icons.inc',
  command: [gen, files('gen_tables.py'), 'icons', '@INPUT@', '@OUTPUT@'])
src += custom_target('s2-settings', input: settings_js, output: 'settings.inc',
  command: [gen, files('gen_tables.py'), 'settings', '@INPUT@', '@OUTPUT@'])
# clipboard history: wlr data-control, bound on our own registry (no change to src/wl)
dc_xml = wlr_dir / 'unstable/wlr-data-control-unstable-v1.xml'
src += custom_target('dc-c', input: dc_xml, output: 'wlr-data-control-unstable-v1-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
src += custom_target('dc-h', input: dc_xml, output: 'wlr-data-control-unstable-v1-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
src += files('kit.cpp', 'icons.cpp', 'clip.cpp', 'hangul.cpp', 'apps.cpp', 'calc.cpp', 'engine.cpp',
             'field.cpp', 'ime.cpp', 'rows.cpp', 'commandbar.cpp', 'register.cpp')
