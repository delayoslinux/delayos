# 하는 일: 파일 탐색기의 C++ 판 delay-files-native 를 만들어요 (core/ 는 화면 없는 부분).
# 부르는 곳: 최상위 meson.build 가 subdir('src/files') 로 불러요 (common_src, common_ui_src 가 먼저 있어야 해요).
subdir('core')
executable('delay-open-with-native', common_src + files('chooser.cpp'),
  dependencies: common_deps + [files_core_dep, delayui, dependency('xkbcommon')],
  install: true, install_dir: get_option('prefix') / 'lib' / 'delayos')
executable('delay-files-native', common_src + common_ui_src + files('main.cpp', 'listing.cpp', 'uiparts.cpp', 'panes.cpp', 'model.cpp'),
  dependencies: common_deps + [files_core_dep, delayui, dependency('xkbcommon')],
  install: true, install_dir: get_option('prefix') / 'lib' / 'delayos')
