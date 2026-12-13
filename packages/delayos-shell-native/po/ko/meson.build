# 하는 일: po/ko/*.po (모듈마다 하나)를 합쳐 delay-shell-native.mo 하나로 만들어요. 고칠 일 없음.
# msgcat --use-first first: msgfmt --check refuses two headers (and a module file without one)
pos = run_command('sh', '-c', 'ls ' + meson.current_source_dir() + '/*.po', check: true).stdout().strip().split('\n')
ko_merged = custom_target('po-ko', input: pos, output: 'ko-merged.po',
  command: [msgcat, '--use-first', '-o', '@OUTPUT@', '@INPUT@'])
custom_target('mo-ko', input: ko_merged, output: 'delay-shell-native.mo',
  command: [msgfmt, '--check', '-o', '@OUTPUT@', '@INPUT@'],
  install: true, install_dir: get_option('localedir') / 'ko' / 'LC_MESSAGES')
