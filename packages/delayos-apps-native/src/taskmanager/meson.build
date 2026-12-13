# 하는 일: 작업 관리자 C++ 판 delay-taskmanager-native 를 만들어요 (창 추적은 sd-bus 로 KWin 스크립트를 받아요).
# 부르는 곳: 최상위 meson.build 가 src/taskmanager 폴더가 있으면 불러요.
executable('delay-taskmanager-native', common_src + common_ui_src + files('main.cpp', 'backend.cpp', 'perf.cpp'),
  dependencies: common_deps + [delayui, dependency('libsystemd')],
  install: true, install_dir: get_option('prefix') / 'lib' / 'delayos')
