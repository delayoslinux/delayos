# 하는 일: 설정 앱 뒷단(sb/) 소스 목록과 시험 도구 delay-settings-sbcli 를 만들어요. 모듈 한 줄에 하나.
# 부르는 곳: src/settings/meson.build (S3) 이 subdir('sb') 로 불러요 (common_src 가 먼저 있어야 해요).
settings_sb_src = files(
  'sbkit.cpp',
)
sbcli = executable('delay-settings-sbcli', common_src + settings_sb_src + files('sbcli.cpp'),
  dependencies: common_deps, install: false)
