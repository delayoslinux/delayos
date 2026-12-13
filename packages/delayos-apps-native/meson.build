# 하는 일: DelayOS 앱 C++ 판(설정, 작업 관리자, 드라이버, 앱 지원, Mac 앱, 계산기, NoBrowser)을 빌드해요. libdelayui(S1) 위에서 돌아요.
# 부르는 곳: packages/delayos-apps-native/PKGBUILD (meson setup / meson compile), 개발자 (빌드 VM).
project('delayos-apps-native', 'cpp',
  version: '0.1.0',
  license: 'GPL-2.0-or-later',
  meson_version: '>= 1.3',
  default_options: ['cpp_std=c++20', 'buildtype=release', 'optimization=2', 'b_lto=true',
                    'b_ndebug=true', 'warning_level=2', 'strip=true', 'cpp_eh=none', 'cpp_rtti=false'])
add_project_arguments('-fno-plt', '-fvisibility=hidden', '-ffunction-sections', '-fdata-sections', language: 'cpp')
add_project_link_arguments('-Wl,--gc-sections', '-Wl,-O1', '-Wl,--as-needed', '-Wl,-z,now', language: 'cpp')
delayui = dependency('delayui')
subdir('src/common')
common_ui_src = files('src/common/uikit.cpp')
# every app folder that exists, in this order (no shared list to edit: an app adds its folder with a meson.build)
fs = import('fs')
foreach a : ['settings', 'nobrowser', 'calc', 'android', 'notepad', 'files', 'store', 'taskmanager', 'drivers', 'welcome', 'macapps', 'winengine', 'snip', 'gamecontrols', 'delaystrap']
  if fs.exists('src' / a / 'meson.build')
    subdir('src' / a)
  endif
endforeach
