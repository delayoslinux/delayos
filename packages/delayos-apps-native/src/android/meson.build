# 하는 일: Android 앱 창의 C++ 판 delay-android-apps-native 를 만들어요.
# 부르는 곳: 최상위 meson.build 가 src/android 폴더가 있으면 불러요.
executable('delay-android-apps-native', common_src + common_ui_src + files('main.cpp'),
  dependencies: common_deps + [delayui, dependency('xkbcommon')],
  install: true, install_dir: get_option('prefix') / 'lib' / 'delayos')
