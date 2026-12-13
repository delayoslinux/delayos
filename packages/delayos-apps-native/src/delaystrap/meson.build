# 하는 일: 로블록스 런처 DelayStrap 의 C++ 판 delay-strap-native 와 뒷단 시험 도구 delay-strap-cli 를 만들어요.
# 부르는 곳: 최상위 meson.build 가 subdir('src/delaystrap') 로 불러요 (common_src, store 의 store_sb_src 가 먼저 있어야 해요).
ds_back_src = files('back.cpp')
executable('delay-strap-cli', common_src + ds_back_src + files('cli.cpp'),
  dependencies: common_deps, include_directories: include_directories('../common'),
  install: false)
if fs.exists('main.cpp')
  executable('delay-strap-native',
    common_src + common_ui_src + store_sb_src + ds_back_src + files('main.cpp'),
    dependencies: common_deps + [delayui, dependency('xkbcommon'), meson.get_compiler('cpp').find_library('dl'), dependency('expat'), dependency('zlib')],
    include_directories: include_directories('../common', '../store'),
    install: true, install_dir: get_option('prefix') / 'lib' / 'delayos')
endif
