"""Media unit tests use isolated fixtures, never a bootable image or a signing key."""
import json
import io
import hashlib
import tarfile
from pathlib import Path
import runpy
import shutil
import subprocess
import tempfile
import unittest
from unittest.mock import patch

here = Path(__file__).resolve().parent
parts = runpy.run_path(str(here / 'iso-parts.py'))
verify = runpy.run_path(str(here / 'verify-iso.py'))


class Media(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.path = Path(self.temp.name)
        self.original = self.path / 'example.iso'
        self.original.write_bytes(bytes(range(256)) * 2 + b'end')

    def test_integrity(self):
        m = parts['split'](self.original, self.path / 'pieces', 255)
        parts['verify'](m)
        output = self.path / 'joined'
        parts['join'](m, output)
        self.assertEqual(output.read_bytes(), self.original.read_bytes())
        with self.assertRaises(FileExistsError):
            parts['join'](m, output)
        self.assertEqual(output.read_bytes(), self.original.read_bytes())
        m.with_name('example.iso.002').write_bytes(b'0' * 255)
        with self.assertRaises(ValueError):
            parts['join'](m, self.path / 'reject')
        self.assertFalse((self.path / 'reject').exists())
        m.write_text(json.dumps({'name': '../example.iso', 'parts': []}))
        with self.assertRaises(ValueError):
            parts['verify'](m)

    def test_recovery_menu_numbers(self):
        # Only the menu function is loaded. Replace all possible actions with
        # stubs and exit before another iteration; no real devices are used.
        src = (here.parent / 'recovery/profile/airootfs/usr/local/bin/delay-recovery').read_text()
        menu = src.split('\nmain_menu() {', 1)[1].split('\n}\n', 1)[0]
        actions = ['startup_repair', 'sysfiles_repair', 'rollback', 'reset_pc', 'shell_prompt',
                   'do_firmware', 'do_continue', 'do_poweroff']
        harness = """set -eu
        t() { printf '%s' "$1"; }
        D() { printf '%s' "$selnum"; }
        W=74
        SYS_NAME=test
        selnum=$1
        """
        harness += ''.join(f'{action}() {{ echo {action}; exit; }}\n' for action in actions)
        for efi in (True, False):
            body = menu.replace('[[ -d /sys/firmware/efi ]]', 'true' if efi else 'false')
            program = harness + 'main_menu() {' + body + '\n}\nmain_menu\n'
            expected = actions if efi else [x for x in actions if x != 'do_firmware']
            for number, action in enumerate(expected, 1):
                result = subprocess.check_output(['bash', '-c', program, 'fixture', str(number)],
                                                 timeout=3, text=True)
                self.assertEqual(result.strip(), action)

    def test_vm_runtime(self):
        usr = self.path / 'usr'
        for name in verify['VM_BINARIES']:
            path = usr / 'bin' / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b'program')
            path.chmod(0o755)
        for name in verify['VM_FILES']:
            path = usr / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b'asset')
        site = usr / 'lib/python3.14/site-packages'
        for name in verify['VM_PYTHON']:
            path = site / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        verify['vm_runtime'](self.path)
        (usr / 'bin/delay-winapp').chmod(0o644)
        with self.assertRaisesRegex(ValueError, 'delay-winapp'):
            verify['vm_runtime'](self.path)
        (usr / 'bin/delay-winapp').chmod(0o755)
        (site / 'libvirt.py').unlink()
        with self.assertRaisesRegex(ValueError, 'Python'):
            verify['vm_runtime'](self.path)
        (site / 'libvirt.py').touch()
        (usr / 'lib/qemu/hw-display-virtio-gpu.so').unlink()
        with self.assertRaisesRegex(ValueError, 'virtio-gpu.so'):
            verify['vm_runtime'](self.path)

    def test_mandatory_files(self):
        tree = self.path / 'recovery/delayos-re'
        files = ['version', 'boot/x86_64/kernel.sha256', 'boot/x86_64/initramfs-delayos.img',
                 'x86_64/airootfs.sfs']
        def restore(f):
            p = tree / f
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text('a' * 64 + '  vmlinuz-linux-delayos\n' if f.endswith('sha256') else 'fixture')
        for f in files:
            restore(f)
        with patch('subprocess.run') as run:
            verify['recovery'](self.path)
            self.assertTrue(run.called)
            verify['recovery'](self.path, 'a' * 64)
            with self.assertRaisesRegex(ValueError, 'does not match'):
                verify['recovery'](self.path, '0' * 64)
            for f in files:
                (tree / f).unlink()
                with self.assertRaises(ValueError):
                    verify['recovery'](self.path)
                restore(f)
            (tree / files[1]).write_text('bad kernel digest')
            with self.assertRaises(ValueError):
                verify['recovery'](self.path)

    @unittest.skipUnless(shutil.which("zstd") and shutil.which("xz"), "zstd and xz required")
    def test_medium_repack(self):
        source = (here.parent / 'build.sh').read_text()
        fn = source[source.index('    medium_xz() ('):source.index('    # Each worker runs one xz')]
        script = fn + 'bash -c \'medium_xz "$1"\' _ "$1"\n'
        pkg = self.path / 'name with spaces.pkg.tar.zst'
        data = bytes(range(256)) * 1024 + bytes(range(255, -1, -1)) * 1024
        packed = subprocess.check_output(['zstd', '-1', '-qc'], input=data)
        pkg.write_bytes(packed[:-6])
        result = subprocess.run(['bash', '-c', script, '_', pkg], capture_output=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(pkg.read_bytes(), packed[:-6])
        self.assertEqual(list(self.path.glob('*.xz*')), [])
        pkg.write_bytes(packed)
        subprocess.run(['bash', '-c', script, '_', pkg], check=True)
        candidate = pkg.with_suffix('.xz')
        self.assertNotEqual(pkg.exists(), candidate.exists())
        tool, saved = ('xz', candidate) if candidate.exists() else ('zstd', pkg)
        self.assertEqual(subprocess.check_output([tool, '-dcq', saved]), data)
        self.assertLessEqual(saved.stat().st_size, len(packed))
        self.assertEqual(list(self.path.glob('*.tmp')), [])
        self.assertEqual(list(self.path.glob('*.bcj')), [])

    def test_offline_package_closure(self):
        pkgs = self.path / 'pkgs'
        pkgs.mkdir()
        profile = self.path / 'packages-medium.x86_64'
        profile.write_text('# Full edition\neditor ondemand\nin-live\n')
        manifest = pkgs / 'install.list'
        manifest.write_text('editor ondemand\nin-live\n')
        archive = pkgs / 'editor-1-1-any.pkg.tar.xz'
        archive.write_bytes(b'fixture')
        digest = hashlib.sha256(archive.read_bytes()).hexdigest()
        metadata = f'%NAME%\neditor\n\n%FILENAME%\n{archive.name}\n\n%SHA256SUM%\n{digest}\n'.encode()
        with tarfile.open(pkgs / 'delayos-medium.db', 'w:gz') as repo:
            item = tarfile.TarInfo('editor-1-1/desc')
            item.size = len(metadata)
            repo.addfile(item, io.BytesIO(metadata))
        check = verify['offline_packages']
        with self.assertRaisesRegex(ValueError, 'in-live'):
            check(self.path, profile, self.path)
        desc = self.path / 'var/lib/pacman/local/in-live-1-1/desc'
        desc.parent.mkdir(parents=True)
        desc.write_text('%NAME%\nin-live\n')
        check(self.path, profile, self.path)
        archive.write_bytes(b'changed')
        with self.assertRaisesRegex(ValueError, 'checksum mismatch'):
            check(self.path, profile, self.path)
        archive.unlink()
        with self.assertRaisesRegex(ValueError, 'Missing archive'):
            check(self.path, profile, self.path)
        manifest.write_text('editor\nin-live\n')
        with self.assertRaisesRegex(ValueError, 'install list'):
            check(self.path, profile, self.path)

    @unittest.skipUnless(shutil.which("xz"), "xz required")
    def test_live_compression_fallback(self):
        source = (here.parent / 'build.sh').read_text()
        script = source[source.index('live_xz=('):source.index('# DelayOS apps: ship Python')]
        config = self.path / 'kernel/linux-delayos/config'
        live = self.path / 'airootfs/etc/mkinitcpio.conf.d/archiso.conf'
        for path in (config, live):
            path.parent.mkdir(parents=True)
        for enabled in (True, False):
            config.write_text('CONFIG_XZ_DEC_X86=y\n' if enabled else '# CONFIG_XZ_DEC_X86 is not set\n')
            previous = 'COMPRESSION="zstd"\nCOMPRESSION_OPTIONS=(-3)\n' if enabled else ''
            live.write_text('HOOKS=(base archiso block)\n' + previous)
            command = 'set -eu; HERE=$1; PROFILE=$1; die() { exit 1; }\n' + script + (
                'source "$live_conf"\nxz "${COMPRESSION_OPTIONS[@]}" -c\n')
            raw = b'kernel driver fixture' * 500
            data = subprocess.check_output(['bash', '-c', command, '_', self.path], input=raw)
            self.assertEqual(subprocess.check_output(['xz', '-dc'], input=data), raw)
            self.assertEqual(data[7], 1)  # XZ check ID 1 is CRC32.
            self.assertEqual('--x86' in live.read_text(), enabled)
            self.assertEqual(live.read_text().count('COMPRESSION_OPTIONS='), 1)
            self.assertIn('COMPRESSION="xz"', live.read_text())
            self.assertIn('HOOKS=(base archiso block)', live.read_text())

    def test_staging_survives_verification(self):
        script = (here.parent / 'build.sh').read_text()
        start = script.index('\nrm -rf "$MEDIUM"\n')
        verify_at = script.index('tools/verify-iso.py')
        end = script.index('sha256sum "$(basename "$ISO")"')
        self.assertLess(verify_at, start)
        self.assertLess(start, end)
        last_cleanup = script.rindex('\nclean_archiso_tmp\n')
        self.assertLess(verify_at, last_cleanup)
        self.assertLess(last_cleanup, end)
        self.assertNotIn('\nclean_archiso_tmp\n', script[script.index('mkarchiso -v -w'):verify_at])

    @unittest.skipUnless(shutil.which('mksquashfs') and shutil.which('unsquashfs'), "squashfs-tools")
    def test_staged_files(self):
        medium = self.path / 'medium'
        tree = medium / 'recovery/delayos-re'
        boot = tree / 'boot/x86_64'
        boot.mkdir(parents=True)
        (boot / 'kernel.sha256').write_text('b' * 64 + '  vmlinuz-linux-delayos\n')
        (boot / 'initramfs-test.img').write_text('initrd')
        (tree / 'version').write_text('fixture')
        (tree / 'x86_64').mkdir()
        subprocess.run(['mksquashfs', str(boot), str(tree / 'x86_64/airootfs.sfs'), '-noappend',
                        '-processors', '1', '-no-progress'], check=True, stdout=subprocess.DEVNULL)
        package = medium / 'pkgs/package'
        package.parent.mkdir()
        package.write_bytes(b'original')
        real_run = subprocess.run

        def extract(args, **kwargs):
            if args[0] != 'xorriso':
                return real_run(args, **kwargs)
            dest = Path(args[-1])
            shutil.copytree(medium, dest)
            if tampered:
                (dest / 'pkgs/package').write_bytes(b'modified')

        with patch('subprocess.run', side_effect=extract):
            tampered = False
            verify['check'](self.original, medium, True, 'b' * 64)
            tampered = True
            with self.assertRaisesRegex(ValueError, 'changed on ISO'):
                verify['check'](self.original, medium, True, 'b' * 64)

    def test_byte_boundary(self):
        with patch('subprocess.run'), patch.dict(verify['check'].__globals__, recovery=lambda *_: None):
            with self.original.open('ab') as f:
                f.truncate(2_000_000_000)
            verify['check'](self.original, None, True)
            with self.original.open('ab') as f:
                f.write(b'+')
            with self.assertRaises(ValueError):
                verify['check'](self.original, None, True)


if __name__ == '__main__':
    unittest.main()
