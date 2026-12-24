#!/usr/bin/env python3
"""Check release media before publishing a checksum. No mounts or signing keys."""
import argparse
import filecmp
from pathlib import Path
import re
import subprocess
import tempfile


def require(value, message):
    if not value:
        raise ValueError(message)


VM_BINARIES = ('delay-winapp', 'systemd-run', 'cat', 'setpriv', 'xfreerdp3', 'virtqemud',
               'qemu-system-x86_64', 'qemu-img', 'swtpm', 'passt')
VM_FILES = ('lib/qemu/hw-display-virtio-gpu.so', 'lib/qemu/hw-display-virtio-gpu-pci.so',
            'share/edk2/x64/OVMF_CODE.4m.fd', 'share/edk2/x64/OVMF_VARS.4m.fd',
            'share/applications/org.delayos.WinApp.Photoshop.desktop')
VM_PYTHON = ('Xlib/__init__.py', 'libvirt.py', 'PySide6/__init__.py')


def vm_runtime(root):
    # Inspect the assembled root without starting a daemon or importing its code.
    usr = root / 'usr'
    for name in VM_BINARIES:
        f = usr / 'bin' / name
        require(f.is_file() and f.stat().st_size and f.stat().st_mode & 0o111, f'Missing VM tool: {name}')
    for name in VM_FILES:
        f = usr / name
        require(f.is_file() and f.stat().st_size, f'Missing VM file: {name}')
    require(any(all((base / name).is_file() for name in VM_PYTHON)
                for base in usr.glob('lib/python3.*/site-packages')), 'Incomplete VM Python packages')
    print('On-demand VM runtime present')


def recovery(tree, kernel_sha256=None):
    re_dir = tree / 'recovery/delayos-re'
    boot = re_dir / 'boot/x86_64'
    for p in [re_dir / 'version', re_dir / 'x86_64/airootfs.sfs', boot / 'kernel.sha256']:
        require(p.is_file() and p.stat().st_size > 0, f'Missing recovery file {p.name}')
    require(any(p.stat().st_size for p in boot.glob('initramfs-*.img') if p.is_file()),
            'Missing recovery initramfs')
    reference = (boot / 'kernel.sha256').read_text()
    require(re.fullmatch(r'[0-9a-f]{64}  vmlinuz-[\w.-]+\n?', reference), 'Invalid recovery kernel reference')
    if kernel_sha256 is not None:
        require(reference[:64] == kernel_sha256, 'Recovery kernel does not match the built kernel')
    subprocess.run(['unsquashfs', '-s', str(re_dir / 'x86_64/airootfs.sfs')],
                   stdout=subprocess.DEVNULL, check=True)


def check(iso, expected, release, kernel_sha256=None):
    size = iso.stat().st_size
    print(f'{iso.name}  {size:,} bytes')
    # Compare each package and recovery file to the prepared medium after the final
    # Secure Boot pass. A missing tree, an empty image or a partial copy is fatal.
    if expected:
        recovery(expected, kernel_sha256)
        for group in ('pkgs', 'recovery'):
            total = sum(p.stat().st_size for p in (expected / group).rglob('*') if p.is_file())
            print(f'{group}  {total:,} bytes')
    with tempfile.TemporaryDirectory(prefix='delayos-medium-') as tmp:
        dest = Path(tmp) / 'delayos'
        subprocess.run(['xorriso', '-report_about', 'SORRY', '-abort_on', 'FAILURE', '-osirrox',
                        'on', '-indev', str(iso.resolve()), '-extract', '/delayos', str(dest)], check=True)
        recovery(dest, kernel_sha256)
        if expected:
            for p in expected.rglob('*'):
                if p.is_file():
                    other = dest / p.relative_to(expected)
                    require(other.is_file() and not other.is_symlink() and filecmp.cmp(p, other, shallow=False),
                            f'Missing or changed on ISO: {p.relative_to(expected)}')
    if release:
        require(size <= 2_000_000_000, f'Release exceeds 2 GB by {size - 2_000_000_000:,} bytes')
    print('Recovery and medium check passed')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('iso', type=Path)
    parser.add_argument('--medium', type=Path)
    parser.add_argument('--live-root', type=Path)
    parser.add_argument('--kernel-sha256')
    parser.add_argument('--release', action='store_true')
    a = parser.parse_args()
    try:
        if a.live_root:
            vm_runtime(a.live_root)
        check(a.iso, a.medium, a.release, a.kernel_sha256)
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        parser.exit(1, f'ISO check failed: {exc}\n')
