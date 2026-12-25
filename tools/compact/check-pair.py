#!/usr/bin/env python3
"""Check that the two compact ISOs form one complete release pair."""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

FILES = ('arch/version', 'EFI/DelayOS/grub.cfg', 'boot/syslinux/archiso_sys-linux.cfg',
         'boot/grub/grub.cfg', 'arch/pkglist.x86_64.txt', 'delayos/media.sha256')


def check(ok, message):
    if not ok:
        raise ValueError(message)


def inspect(path, flavor):
    check(0 < path.stat().st_size <= 2_000_000_000, f'{path}: unexpected size')
    with tempfile.TemporaryDirectory() as tmp:
        extract = ['xorriso', '-no_rc', '-report_about', 'SORRY', '-abort_on', 'FAILURE',
                   '-osirrox', 'on', '-indev', str(path)]
        for i, name in enumerate(FILES):
            extract += ['-extract', '/' + name, f'{tmp}/{i}']
        subprocess.run(extract, check=True, stdout=subprocess.DEVNULL)
        version, efi, bios, loop, packages, manifest = [
            (Path(tmp) / str(i)).read_text() for i in range(len(FILES))]
    match = re.fullmatch(r'(\d{4}\.\d{2}\.\d{2})-' + flavor, version.strip())
    check(match, f'{path}: expected {flavor} volume')
    check("set delayos_flavor='" + flavor + "'" in efi, f'{path}: EFI flavor mismatch')
    check(any(re.fullmatch(r'linux-delayos 7\.4\.\d+-\d+', line) for line in packages.splitlines()),
          f'{path}: general kernel absent')
    check(any(line.endswith('/recovery/delayos-re/x86_64/airootfs.sfs')
              for line in manifest.splitlines()), f'{path}: no recovery root')
    primary = ['delay.lang=ko', 'delay.flavor=ko'] if flavor == 'ko' else []
    # delay-livelang consumes the last delay.lang argument.
    other = primary + ['delay.lang=en' if flavor == 'ko' else 'delay.lang=ko']
    for label, data, total in [('EFI', efi, 3), ('BIOS', bios, 3), ('loopback', loop, 2)]:
        commands = [line.split() for line in data.splitlines()
                    if line.strip().startswith(('linux /arch/boot/', 'APPEND '))]
        context = f'{path}: {label}'
        check(len(commands) == total, f'{context}: unexpected boot entries')
        for i, options in enumerate(commands):
            lang = [arg for arg in options if arg.startswith(('delay.lang=', 'delay.flavor='))]
            check(lang == (other if i == total-1 else primary), f'{context}: entry {i+1} language')
            check('systemd.show_status=false' in options, f'{context}: status text enabled')
            if total == 3 and i == 1:
                display = 'video=efifb:1024x768' if label == 'EFI' else 'vga=791'
                for opt in ('nomodeset', display, 'fbcon=vc:2-63', 'quiet', 'splash'):
                    check(options.count(opt) == 1, f'{context}: missing or duplicated {opt}')
            else:
                check('nomodeset' not in options, f'{context}: wrong graphics mode')
    return match[1], packages, manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('korean', type=Path)
    parser.add_argument('global_iso', type=Path)
    args = parser.parse_args()
    try:
        ko = inspect(args.korean, 'ko')
        gl = inspect(args.global_iso, 'global')
        check(ko == gl, 'Build date, package list or payload manifest differs')
    except (OSError, ValueError, subprocess.CalledProcessError) as e:
        parser.exit(1, f'{e}\n')
    print(f'{ko[0]}: Korean and global media match. Boot languages and safe graphics verified.')


if __name__ == '__main__':
    main()
