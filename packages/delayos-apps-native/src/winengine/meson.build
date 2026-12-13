# 하는 일: 딜레이엔진(Windows 프로그램 실행 창, 앱별 실행 방식, Wine 재시도 질문)의 C++ 판 delay-winengine-native 를 만들어요.
# 부르는 곳: 최상위 meson.build 가 subdir('src/winengine') 로 불러요 (common_src 가 먼저 있어야 해요).
executable('delay-winengine-native', common_src + common_ui_src + files('main.cpp'),
  dependencies: common_deps + [delayui, dependency('libsystemd'), dependency('xkbcommon')],
  install: true, install_dir: get_option('prefix') / 'lib' / 'delayos')
