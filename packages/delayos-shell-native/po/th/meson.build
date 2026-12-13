# 하는 일: 이 언어의 카탈로그(영어 → 한국어 po/ko → 이 언어, usr/share/delayos/i18n/<lang>.json)를 만들어요.
# 모든 언어 폴더가 같은 내용이에요 (변수 lang, json 은 위 meson.build 가 정해요). 고칠 일 없음.
lpo = custom_target('po-' + lang, input: [json, ko_merged], output: lang + '.po', capture: true,
  command: [find_program('python3'), files('../../src/settings/tr-catalog.py'), lang, '@INPUT0@', '@INPUT1@'])
custom_target('mo-' + lang, input: lpo, output: 'delay-shell-native.mo',
  command: [msgfmt, '-o', '@OUTPUT@', '@INPUT@'],
  install: true, install_dir: get_option('localedir') / lang / 'LC_MESSAGES')
