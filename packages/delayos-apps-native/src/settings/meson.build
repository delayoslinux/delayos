# 하는 일: 설정 앱(delay-settings-native)을 빌드해요. 뒷단 목록은 sb/meson.build, 페이지는 pages/*.cpp 를 다 넣어요
#          (페이지 파일을 더하는 세션이 이 파일을 고칠 필요가 없게).
# 부르는 곳: 최상위 meson.build 가 subdir('src/settings') 로 불러요.
subdir('sb')
settings_pages = run_command('sh', '-c', 'cd "$MESON_SOURCE_ROOT/$MESON_SUBDIR" && ls pages/*.cpp 2>/dev/null | sort',
  check: false).stdout().split()
executable('delay-settings-native',
  common_src + common_ui_src + settings_sb_src + files('app.cpp', 'registry.cpp') + files(settings_pages),
  dependencies: common_deps + settings_sb_deps + [delayui, dependency('libjpeg'), dependency('libwebp')],
  install: true, install_dir: get_option('prefix') / 'lib/delayos')
