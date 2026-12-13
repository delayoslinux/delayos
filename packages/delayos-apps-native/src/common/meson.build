# 하는 일: 공용 도구(syskit: 명령 실행, KDE 설정, JSON, 번역, .desktop) 소스 목록이에요.
# 부르는 곳: 최상위 meson.build 가 subdir('src/common') 로 불러요; 앱마다 common_src 를 함께 빌드해요.
common_src = files(
  'syskit.cpp',
  'drivers.cpp',
  'support.cpp',
)
common_deps = [dependency('threads')]
