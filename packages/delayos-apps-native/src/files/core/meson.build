# 하는 일: 파일 탐색기 C++ 뒷단(core/)을 정적 라이브러리로 만들고, 시험 도구와 썸네일 도우미를 만들어요.
# 부르는 곳: src/files/meson.build (S2) 가 subdir('core') 로 불러요. 화면 쪽은 files_core_dep 을 써요.
files_core_deps = [
  dependency('threads'),
  dependency('libarchive'),
  dependency('libpng'),
  dependency('libjpeg'),
  dependency('libwebp'),
  dependency('libwebpdemux'),
  dependency('libsystemd'),
]
files_core_lib = static_library('files-core',
  'util.cpp', 'fileops.cpp', 'transfer.cpp', 'ops.cpp', 'archives.cpp', 'drives.cpp', 'mime.cpp', 'apps.cpp',
  'info.cpp', 'thumbs.cpp',
  dependencies: files_core_deps,
  cpp_args: ['-DDSF_THUMBQ="' + get_option('prefix') / 'lib/delayos/delay-files-thumbq' + '"'],
)
files_core_dep = declare_dependency(link_with: files_core_lib, include_directories: include_directories('.'),
  dependencies: files_core_deps)

# syskit (sk::) comes from src/common: the app links common_src itself, so the library leaves it out
files_core_common = is_variable('common_src') ? common_src : files('../../common/syskit.cpp')
executable('delay-files-core-test', files('coretest.cpp') + files_core_common, dependencies: files_core_dep, install: false)

qt6_gui = dependency('qt6', modules: ['Gui'], required: false)
if qt6_gui.found()
  executable('delay-files-thumbq', '../thumbq/thumbq.cpp', dependencies: qt6_gui,
    install: true, install_dir: get_option('prefix') / 'lib/delayos')
endif
