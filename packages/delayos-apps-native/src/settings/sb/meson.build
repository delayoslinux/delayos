# 하는 일: 설정 앱 뒷단(sb/) 소스 목록과 시험 도구 delay-settings-sbcli 를 만들어요. 모듈 한 줄에 하나.
# 부르는 곳: src/settings/meson.build (S3) 이 subdir('sb') 로 불러요 (common_src 가 먼저 있어야 해요).
settings_sb_src = files(
  'sbkit.cpp',
  'access.cpp',
  'bt.cpp',
  'gamecontrols.cpp',
  'gamepad.cpp',
  'iccprof.cpp',
  'inputdev.cpp',
  'net.cpp',
  'netadv.cpp',
  'notify.cpp',
  'notifyevents.cpp',
  'power.cpp',
  'printers.cpp',
  'sound.cpp',
  'soundadv.cpp',
  'appearance.cpp',
  'looks.cpp',
  'defaultapps.cpp',
  'autostartadd.cpp',
  'filetypes.cpp',
  'timelang.cpp',
  'regionfmt.cpp',
  'accounts.cpp',
  'loginopts.cpp',
  'keys.cpp',
  'users.cpp',
  'system.cpp',
  'display.cpp',
  'tools.cpp',
  'hwinfo.cpp',
  'installed.cpp',
)
# bt (BlueZ) and power (PowerDevil) talk D-Bus through sd-bus
settings_sb_deps = [dependency('libsystemd')]
sbcli = executable('delay-settings-sbcli', common_src + settings_sb_src + files('sbcli.cpp'),
  dependencies: common_deps + settings_sb_deps, install: false)
