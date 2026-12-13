# 하는 일: 메모장의 C++ 판 delay-notepad-native 를 만들어요.
# 부르는 곳: 최상위 meson.build 가 subdir('src/notepad') 로 불러요 (common_src 가 먼저 있어야 해요).
executable('delay-notepad-native', common_src + common_ui_src + files('main.cpp'),
  dependencies: common_deps + [delayui, dependency('xkbcommon')],
  install: true, install_dir: get_option('prefix') / 'lib' / 'delayos')
