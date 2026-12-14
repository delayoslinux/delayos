# 하는 일: 캡처 도구의 C++ 판 delay-snip-native 를 만들어요 (편집 창, 화면별 오버레이, PNG/JPEG 저장).
# 부르는 곳: 최상위 meson.build 가 subdir('src/snip') 로 불러요 (common_src, common_ui_src 가 먼저 있어야 해요).
executable('delay-snip-native', common_src + common_ui_src + files('main.cpp', 'overlay.cpp', 'backend.cpp'),
  dependencies: common_deps + [delayui, dependency('libsystemd'), dependency('xkbcommon'), dependency('libpng'),
                               dependency('libjpeg'), dependency('pixman-1')],
  install: true, install_dir: get_option('prefix') / 'lib' / 'delayos')
# KWin lets delay-snip-native call ScreenShot2 itself (no spectacle process per capture)
install_data('org.delayos.SnipCapture.desktop', install_dir: get_option('datadir') / 'applications')
