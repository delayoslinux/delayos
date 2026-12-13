# 하는 일: '앱 지원' 창과 라이브 첫 창의 C++ 판 delay-welcome-native 를 만들어요. 설치·제거는 스토어 뒷단(store_sb_src)을 같이 써요.
# 부르는 곳: 최상위 meson.build 가 src/welcome 폴더가 있으면 불러요 (src/store 가 먼저라 store_sb_src 가 있어요).
executable('delay-welcome-native', common_src + common_ui_src + store_sb_src + files('main.cpp'),
  dependencies: common_deps + [delayui, meson.get_compiler('cpp').find_library('dl'), dependency('expat'), dependency('zlib')],
  include_directories: include_directories('../common'),
  install: true, install_dir: get_option('prefix') / 'lib' / 'delayos')
