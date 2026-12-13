# 하는 일: NoBrowser(웹 브라우저 없음 창)의 C++ 판 delay-nobrowser-native 를 만들어요.
# 부르는 곳: 최상위 meson.build 가 subdir('src/nobrowser') 로 불러요 (common_src 가 먼저 있어야 해요).
executable('delay-nobrowser-native', common_src + files('main.cpp'),
  dependencies: common_deps + [delayui, dependency('xkbcommon')],
  install: true, install_dir: get_option('prefix') / 'lib' / 'delayos')
