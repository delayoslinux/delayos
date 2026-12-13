# 하는 일: 스토어(delay-store-native) 뒷단 소스 목록과 시험 도구 delay-store-sbcli 를 만들어요.
# 부르는 곳: 최상위 meson.build 가 subdir('src/store') 로 불러요 (common_src 가 먼저 있어야 해요).
store_sb_src = files(
  'storegames.cpp',
  'storeback.cpp',
  'installer.cpp',
  'linuxapps.cpp',
)
executable('delay-store-sbcli', common_src + store_sb_src + files('sbcli.cpp'),
  dependencies: common_deps + [meson.get_compiler('cpp').find_library('dl'), dependency('expat'), dependency('zlib')], include_directories: include_directories('../common'),
  install: false)

# 화면까지 포함한 앱. /usr/lib/delayos/delay-store-native 로 설치돼요 (런처가 있으면 이걸 써요).
executable('delay-store-native',
  common_src + common_ui_src + store_sb_src + files('state.cpp', 'widgets.cpp', 'pages.cpp', 'pages2.cpp', 'pages3.cpp', 'macback.cpp', 'app.cpp'),
  dependencies: common_deps + [delayui, dependency('xkbcommon'), meson.get_compiler('cpp').find_library('dl'), dependency('expat'), dependency('zlib')],
  include_directories: include_directories('../common'),
  install: true, install_dir: get_option('libdir') / 'delayos')
