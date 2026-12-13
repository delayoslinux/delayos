# 하는 일: 게임 컨트롤의 C++ 판 delay-gamecontrols-native 를 만들어요 (오버레이 레이어, 편집 모드, 입력 도우미 연결).
# 부르는 곳: 최상위 meson.build 가 subdir('src/gamecontrols') 로 불러요 (common_src, common_ui_src 가 먼저 있어야 해요).
executable('delay-gamecontrols-native', common_src + common_ui_src + files('main.cpp'),
  dependencies: common_deps + [delayui, dependency('libsystemd'), dependency('xkbcommon')],
  install: true, install_dir: get_option('prefix') / 'lib' / 'delayos')
