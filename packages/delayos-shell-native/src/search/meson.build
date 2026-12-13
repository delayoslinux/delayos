# S2 (search): shared search engine, text field + IME, clipboard history, command bar popup.
# Tables generated at build time from the QML shell / Settings app so both shells say the same thing.
profile_usr = root_dir / 'profile/airootfs/usr'   # root_dir: meson.build (external/ in the clean chroot)
settings_js = profile_usr / 'share/delayos/apps/settings/qml/registry.js'
gen = find_program('python3')
src += custom_target('s2-settings', input: settings_js, output: 'settings.inc',
  command: [gen, files('gen_tables.py'), 'settings', '@INPUT@', '@OUTPUT@'])
src += files('kit.cpp', 'clip.cpp', 'hangul.cpp', 'apps.cpp', 'calc.cpp', 'engine.cpp',
             'field.cpp', 'ime.cpp', 'rows.cpp', 'commandbar.cpp', 'register.cpp')
