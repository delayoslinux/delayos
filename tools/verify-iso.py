#!/usr/bin/env python3
"""Check release media before publishing a checksum. No mounts or signing keys."""
import argparse
import filecmp
import hashlib
import tarfile
from pathlib import Path
import re
import subprocess
import tempfile


def require(value, message):
    if not value:
        raise ValueError(message)


GAME_BINARIES = ('delay-winengine', 'delay-bench', 'gamemoderun', 'gamescope', 'mangohud', 'steam')
GAME_FILES = ('lib/libvulkan.so.1', 'lib32/libvulkan.so.1', 'lib/libgamemode.so.0')


def gaming_runtime(root):
    """Check the full offline edition without launching apps or probing the host GPU."""
    usr = root / 'usr'
    for name in GAME_BINARIES:
        f = usr / 'bin' / name
        require(f.is_file() and f.stat().st_size and f.stat().st_mode & 0o111, f'Missing gaming tool: {name}')
    for name in GAME_FILES:
        f = usr / name
        require(f.is_file() and f.stat().st_size, f'Missing gaming library: {name}')
    print('Gaming runtime present')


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


def offline_packages(tree, package_list, live_root):
    """Verify the local pacman repository and packages already installed on the live system."""
    pkgs = tree / 'pkgs'
    db = pkgs / 'delayos-medium.db'
    manifest = pkgs / 'install.list'
    for p in (db, manifest):
        require(p.is_file() and not p.is_symlink() and p.stat().st_size, f'Missing {p.name}')

    def entries(path):
        return [tuple(line.split('#', 1)[0].split()) for line in path.read_text().splitlines()
                if line.split('#', 1)[0].strip()]

    requested = entries(package_list)
    require(requested and entries(manifest) == requested, 'Full offline install list changed')
    available = set()
    archives = set()
    with tarfile.open(db, 'r:*') as repo:
        for item in repo:
            if not item.isfile() or not item.name.endswith('/desc'):
                continue
            require(item.size <= 4 * 1024 * 1024, 'Unexpectedly large package description')
            fields = repo.extractfile(item).read().decode().splitlines()

            def field(key):
                label = f'%{key}%'
                require(label in fields and fields.index(label) + 1 < len(fields), f'Missing {key} in {item.name}')
                return fields[fields.index(label) + 1]

            name, filename = field('NAME'), field('FILENAME')
            require(name and name not in available and filename not in archives, 'Duplicate package entry')
            require(Path(filename).name == filename and filename.endswith(('.pkg.tar', '.pkg.tar.zst', '.pkg.tar.xz')),
                    f'Invalid offline filename for {name}')
            archive = pkgs / filename
            require(archive.is_file() and not archive.is_symlink() and archive.stat().st_size > 0,
                    f'Missing archive for {name}')
            with archive.open('rb') as src:
                digest = hashlib.file_digest(src, 'sha256').hexdigest()
            require(digest == field('SHA256SUM'), f'Offline checksum mismatch for {name}')
            available.add(name)
            archives.add(filename)
    require(archives and archives == {p.name for p in pkgs.glob('*.pkg.tar*') if not p.name.endswith('.sig')},
            'Offline package index and archives differ')
    if live_root:
        local = live_root / 'var/lib/pacman/local'
        for desc in local.glob('*/desc'):
            fields = desc.read_text().splitlines()
            if '%NAME%' in fields and fields.index('%NAME%') + 1 < len(fields):
                available.add(fields[fields.index('%NAME%') + 1])
    missing = sorted({row[0] for row in requested} - available)
    require(not missing, 'Missing offline packages: ' + ', '.join(missing))
    print(f'Checked {len(archives)} archives and {len(requested)} requested packages')


def _file_digest(p, algo):
    with p.open('rb') as handle:
        return hashlib.file_digest(handle, algo).hexdigest()


def compact(iso, work, physical, reader):
    """Read back every file using the same read path as the initramfs, without mounts."""
    require(reader and reader.is_file(), 'Specify the locally built --compact-reader for this ISO')
    require((physical / 'compact-v1').read_bytes() == b'DelayOS read-only compact media 1\n',
            'Unrecognized media format')
    arch = work / 'physical-arch'
    subprocess.run(['xorriso', '-no_rc', '-report_about', 'SORRY', '-abort_on', 'FAILURE',
                    '-osirrox', 'on', '-indev', str(iso.resolve()), '-extract', '/arch', str(arch)], check=True)
    sfs = arch / 'x86_64/airootfs.sfs'
    outer = (arch / 'x86_64/airootfs.sha512').read_text().split()
    require(outer == [_file_digest(sfs, 'sha512'), 'airootfs.sfs'], 'Outer squashfs SHA-512 mismatch')
    volume = work / 'volume'
    subprocess.run(['unsquashfs', '-no-progress', '-processors', '3', '-d', str(volume), str(sfs),
                    'delayos.media'], check=True, stdout=subprocess.DEVNULL)
    boot = arch / 'boot/x86_64'
    cmd = [str(reader.resolve()), str(volume / 'delayos.media'), str(boot / 'vmlinuz-linux-delayos'),
           str(boot / 'initramfs-linux-delayos.img')]
    expected = {}
    for line in (physical / 'media.sha256').read_text().splitlines():
        digest, name = line.split('  ', 1)
        require(re.fullmatch(r'[0-9a-f]{64}', digest) and name not in expected, 'Invalid media manifest')
        expected[name] = digest
    listing = subprocess.check_output(cmd + ['--list'], text=True).splitlines()
    decoded = work / 'decoded'
    total = 0
    for line in listing:
        size, name = line.split(' ', 1)
        total += int(size)
        require(0 < int(size) <= 16 << 30 and total <= 32 << 30, 'Unexpected compact payload size')
        require(name in expected and name.startswith(('arch/x86_64/', 'delayos/')) and
                all(re.fullmatch(r'[a-zA-Z0-9_+@:-][a-zA-Z0-9_+.@:-]*', c) for c in name.split('/')),
                'Invalid or unlisted compact media path')
        target = decoded / name
        target.parent.mkdir(parents=True, exist_ok=True)
        with target.open('xb') as out:
            subprocess.run(cmd + ['--cat', '/' + name], stdout=out, check=True)
        require(target.stat().st_size == int(size) and _file_digest(target, 'sha256') == expected.pop(name),
                f'Compact file mismatch: {name}')
    require(not expected, 'Missing files from compact media')
    inner = decoded / 'arch/x86_64'
    require((inner / 'airootfs.sha512').read_text().split() ==
            [_file_digest(inner / 'airootfs.sfs', 'sha512'), 'airootfs.sfs'], 'Live squashfs SHA-512 mismatch')
    subprocess.run(['unsquashfs', '-s', str(inner / 'airootfs.sfs')], stdout=subprocess.DEVNULL, check=True)
    for name in ('pkgs/delayos-medium.db', 'pkgs/install.list'):
        require(filecmp.cmp(physical / name, decoded / 'delayos' / name, shallow=False),
                'Windows staging index and offline repository disagree')
    print(f'Verified {len(listing)} files, {total:,} bytes before compression')
    return decoded / 'delayos'


def check(iso, expected, release, kernel_sha256=None, package_list=None, live_root=None, compact_reader=None):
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
        if (dest / 'compact-v1').is_file():
            dest = compact(iso, Path(tmp), dest, compact_reader)
        recovery(dest, kernel_sha256)
        if package_list:
            offline_packages(dest, package_list, live_root)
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
    parser.add_argument('--offline-list', type=Path, help='required packages for a full offline build')
    parser.add_argument('--compact-reader', type=Path, help='locally compiled delay-media for compact images')
    parser.add_argument('--release', action='store_true')
    a = parser.parse_args()
    try:
        if a.live_root and a.offline_list:
            gaming_runtime(a.live_root)
        check(a.iso, a.medium, a.release, a.kernel_sha256, a.offline_list, a.live_root, a.compact_reader)
    except (OSError, ValueError, tarfile.TarError, subprocess.CalledProcessError) as exc:
        parser.exit(1, f'ISO check failed: {exc}\n')
