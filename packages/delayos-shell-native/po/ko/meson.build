# 하는 일: po/ko/*.po (모듈마다 하나)를 합쳐 delay-shell-native.mo 하나로 만들어요. 고칠 일 없음.
pos = run_command('sh', '-c', 'ls ' + meson.current_source_dir() + '/*.po', check: true).stdout().strip().split('\n')
custom_target('mo-' + fs.name(meson.current_source_dir()), input: pos, output: 'delay-shell-native.mo',
  command: [msgfmt, '--check', '-o', '@OUTPUT@', '@INPUT@'],
  install: true, install_dir: get_option('localedir') / fs.name(meson.current_source_dir()) / 'LC_MESSAGES')
