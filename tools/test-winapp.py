"""Mock the guest. These tests must never start a user's VM."""
from importlib.machinery import SourceFileLoader
from importlib.util import module_from_spec, spec_from_loader
import os
import tempfile
from contextlib import contextmanager
from pathlib import Path
import signal
import unittest
from unittest.mock import Mock, patch

src = Path(__file__).resolve().parents[1] / 'profile/airootfs/usr/bin/delay-winapp'
loader = SourceFileLoader('delay_winapp', str(src))
app = module_from_spec(spec_from_loader(loader.name, loader))
loader.exec_module(app)
cfg = dict(uuid='0e25de9b-7b79-452f-b404-fcb62c8d70a2', port=33891,
           user='test user', alias='Photoshop', sha256='cd' * 32)


class Lifecycle(unittest.TestCase):
    def setUp(self):
        self.win = Mock()
        self.win.visible.return_value = False
        self.vm = Mock()
        self.vm.ID.return_value = 7
        self.fresh = self.vm.connect.return_value.lookupByUUIDString.return_value
        self.fresh.ID.return_value = 7
        self.vm.autostart.return_value = False
        self.vm.isPersistent.return_value = True
        self.vm.isActive.return_value = False
        def state(active):
            def change(*args):
                self.vm.isActive.return_value = active
            return change
        self.vm.create.side_effect = state(True)
        self.vm.managedSave.side_effect = state(False)
        self.vm.shutdown.side_effect = state(False)
        self.conn = Mock()
        self.conn.lookupByUUIDString.return_value = self.vm
        tmp = Path(self.enterContext(tempfile.TemporaryDirectory()))

        @contextmanager
        def local_guard(vm, data):
            app.own(vm, tmp)
            try:
                yield vm
            finally:
                app.release(self.conn, data['uuid'], tmp)
        self.enterContext(patch.object(app, 'guarded', local_guard))
        self.ready = self.enterContext(patch.object(app, 'ready'))
        self.remote = self.enterContext(patch.object(app, 'remote'))

    def launch(self, pw='local test'):
        app.session(app.domain(self.conn, cfg), cfg, pw, self.win)

    def test_options(self):
        args = app.client_args(app.validate(cfg))
        self.assertIn('/from-stdin:force', args)
        self.assertIn('-grab-keyboard', args)
        self.assertIn('-clipboard', args)
        self.assertIn('/app:program:||Photoshop,name:Photoshop', args)
        self.assertIn('/cert:fingerprint:sha256:' + cfg['sha256'], args)
        self.assertIn('/wm-class:' + app.CLASS, args)
        self.assertFalse(any(a.startswith(('/drive:', '/p:', '/cert:ignore')) for a in args))

    def test_invalid(self):
        for field, value in [('alias', 'x,cmd:y'), ('port', -1), ('uuid', 'demo'),
                             ('sha256', 'abcd'), ('user', 'a\nb'), ('password', 'do not save')]:
            with self.assertRaises(app.Problem):
                app.validate(dict(cfg, **{field: value}))

    def test_no_password(self):
        self.launch('')
        self.vm.create.assert_not_called()

    def test_success(self):
        self.launch()
        self.vm.create.assert_called_once()
        self.remote.assert_called_once()
        self.vm.managedSave.assert_called_once()
        self.assertFalse(self.vm.isActive())

    def test_already_running(self):
        self.vm.isActive.return_value = True
        with self.assertRaises(app.Problem):
            self.launch()
        self.vm.create.assert_not_called()
        self.vm.managedSave.assert_not_called()

    def test_autostart(self):
        self.vm.autostart.return_value = True
        with self.assertRaises(app.Problem):
            self.launch()
        self.vm.create.assert_not_called()

    def test_concurrent_start(self):
        self.vm.create.side_effect = OSError()
        with self.assertRaises(OSError):
            self.launch()
        self.vm.managedSave.assert_not_called()

    def test_window_already_open(self):
        self.win.visible.return_value = True
        with self.assertRaises(app.Problem):
            self.launch()
        self.vm.create.assert_not_called()

    def test_restarted_by_other_client(self):
        self.remote.side_effect = lambda *_: setattr(self.fresh.ID, 'return_value', 8)
        self.launch()
        self.vm.managedSave.assert_not_called()
        self.vm.shutdown.assert_not_called()
        self.vm.suspend.assert_not_called()

    def test_restart_during_boot(self):
        self.ready.side_effect = lambda *_: setattr(self.fresh.ID, 'return_value', 8)
        with self.assertRaises(app.Problem):
            self.launch()
        self.remote.assert_not_called()
        self.vm.managedSave.assert_not_called()

    def test_interrupt_during_probe(self):
        def signal_during_probe(*_):
            try:
                os.kill(os.getpid(), signal.SIGHUP)
            except Exception:
                self.fail("logout swallowed by probe")
        self.remote.side_effect = signal_during_probe
        with self.assertRaises(app.Problem):
            self.launch()
        self.assertFalse(self.vm.isActive())

    def test_network_timeout(self):
        self.ready.side_effect = TimeoutError()
        with self.assertRaises(TimeoutError):
            self.launch()
        self.assertFalse(self.vm.isActive())
        self.remote.assert_not_called()

    def test_client_failure(self):
        self.remote.side_effect = OSError()
        with self.assertRaises(OSError):
            self.launch()
        self.assertFalse(self.vm.isActive())

    def test_logout(self):
        self.remote.side_effect = lambda *_: os.kill(os.getpid(), signal.SIGHUP)
        with self.assertRaises(app.Problem):
            self.launch()
        self.assertFalse(self.vm.isActive())

    def test_fallback(self):
        self.vm.managedSave.side_effect = OSError()
        self.launch()
        self.vm.shutdown.assert_called_once()
        self.assertFalse(self.vm.isActive())

    def test_failure_is_visible(self):
        self.vm.managedSave.side_effect = OSError()
        self.vm.shutdown.side_effect = OSError()
        with self.assertRaises(app.Problem):
            self.launch()
        self.vm.suspend.assert_called_once()
        self.vm.destroy.assert_not_called()


class Memory(unittest.TestCase):
    def setUp(self):
        self.vm = Mock()
        self.vm.ID.return_value = 7
        self.fresh = self.vm.connect.return_value.lookupByUUIDString.return_value
        self.fresh.ID.return_value = 7
        self.vm.XMLDesc.return_value = "<domain><devices><memballoon model='virtio'/></devices></domain>"
        self.gib = app.GuestMemory.GIB
        self.mem = app.GuestMemory(self.vm)
        self.stats = dict(actual=16*self.gib, unused=9*self.gib, usable=10*self.gib, swap_out=0)
        self.vm.memoryStats.return_value = self.stats
        self.now = 0

    def tick(self, n=1):
        for _ in range(n):
            self.now += 3
            self.stats.update(last_update=1000+self.now, actual=self.mem.target)
            with patch.object(app.time, 'time', return_value=1000+self.now):
                self.mem.tick(self.now)

    def test_no_guest_support(self):
        self.vm.XMLDesc.return_value = '<domain><devices/></domain>'
        self.mem.start(0)
        self.assertIsNone(self.mem.due)
        self.vm.setMemoryFlags.assert_not_called()

    def test_small_guest(self):
        self.stats.update(actual=8*self.gib)
        self.mem.start(0)
        self.assertIsNone(self.mem.due)
        self.vm.setMemoryStatsPeriod.assert_not_called()

    def test_pass_through(self):
        self.vm.XMLDesc.return_value = "<domain><devices><memballoon model='virtio'/><hostdev/></devices></domain>"
        self.mem.start(0)
        self.assertIsNone(self.mem.due)

    def test_restart_while_ballooned(self):
        self.mem.start(0)
        self.tick(4)
        self.assertLess(self.mem.target, self.mem.base)
        self.fresh.ID.return_value = 8
        self.vm.reset_mock()
        self.mem.close()
        self.vm.setMemoryStatsPeriod.assert_not_called()
        self.vm.setMemoryFlags.assert_not_called()

    def test_retry_failed_restore(self):
        self.mem.start(0)
        self.tick(4)
        self.vm.setMemoryFlags.side_effect = [OSError(), 0]
        self.mem.close()
        self.assertLess(self.mem.target, self.mem.base)
        self.mem.close()
        self.assertEqual(self.mem.target, self.mem.base)

    def test_stop_on_stale_stats(self):
        self.mem.start(0)
        self.tick(4)
        self.assertLess(self.mem.target, self.mem.base)
        for t in [15, 18, 21]:
            self.mem.tick(t)
        self.assertIsNone(self.mem.due)
        self.vm.setMemoryFlags.assert_called_with(16*self.gib, 1)
        self.vm.setMemoryStatsPeriod.assert_called_with(0, 1)

    def test_floor_and_restore(self):
        self.mem.start(0)
        self.tick(3)
        self.vm.setMemoryFlags.assert_not_called()
        self.tick()
        self.vm.setMemoryFlags.assert_called_with(16*self.gib - self.gib//2, 1)
        self.tick(42)
        self.assertEqual(self.mem.target, 12*self.gib)
        self.mem.close()
        self.vm.setMemoryFlags.assert_called_with(16*self.gib, 1)
        self.vm.setMemoryStatsPeriod.assert_called_with(0, 1)

    def test_app_floor(self):
        self.stats.update(actual=10*self.gib)
        self.mem.start(0)
        self.tick(23)
        self.assertEqual(self.mem.target, 9*self.gib)

    def test_pressure(self):
        self.mem.start(0)
        self.tick(6)
        self.stats['usable'] = self.gib
        self.tick()
        self.vm.setMemoryFlags.assert_called_with(self.mem.base, 1)
        self.stats['usable'] = 9*self.gib
        self.tick(15)
        self.assertEqual(self.mem.target, self.mem.base)

    def test_swap(self):
        self.mem.start(0)
        self.tick(6)
        self.stats['swap_out'] = 512
        self.tick()
        self.vm.setMemoryFlags.assert_called_with(16*self.gib, 1)

    def test_missing_counters(self):
        self.stats = self.vm.memoryStats.return_value = dict(actual=16*self.gib, available=16*self.gib)
        self.mem.start(0)
        self.tick(6)
        self.assertIsNone(self.mem.due)
        self.vm.setMemoryFlags.assert_not_called()

    def test_unsupported_resize(self):
        self.vm.setMemoryFlags.side_effect = OSError()
        self.mem.start(0)
        self.tick(5)
        self.assertIsNone(self.mem.due)
        self.vm.setMemoryStatsPeriod.assert_called_with(0, 1)


class Supervision(unittest.TestCase):
    def setUp(self):
        self.path = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.vm = Mock()
        self.vm.ID.return_value = 17
        self.vm.connect.return_value.lookupByUUIDString.return_value = self.vm
        self.conn = Mock()
        self.conn.lookupByUUIDString.return_value = self.vm
        self.vm.isActive.return_value = True
        self.vm.managedSave.side_effect = lambda *_: setattr(self.vm.isActive, 'return_value', False)

    def release(self):
        app.release(self.conn, cfg['uuid'], self.path)

    def test_no_marker_no_touch(self):
        self.release()
        self.conn.lookupByUUIDString.assert_not_called()

    def test_failed_create_cannot_adopt_existing_domain(self):
        self.vm.create.side_effect = OSError()
        with self.assertRaises(OSError):
            app.own(self.vm, self.path)
        self.release()
        self.vm.managedSave.assert_not_called()

    def test_failed_marker_stops_guest(self):
        with self.assertRaises(OSError):
            app.own(self.vm, self.path / 'absent')
        self.vm.managedSave.assert_called_once()

    def test_restart_does_not_stop_new_instance(self):
        app.own(self.vm, self.path)
        self.vm.ID.return_value = 20
        self.release()
        self.vm.managedSave.assert_not_called()

    def test_stop_is_idempotent(self):
        app.own(self.vm, self.path)
        self.release()
        self.release()
        self.vm.managedSave.assert_called_once()

    def test_restore_balloon_before_save(self):
        import json
        app.own(self.vm, self.path)
        (self.path / 'balloon').write_text(json.dumps(dict(id=17, base=10485760, period=0)))
        self.vm.memoryStats.side_effect = [dict(actual=9961472), dict(actual=10485760), dict(actual=10485760)]
        xml = "<domain><currentMemory unit='KiB'>{}</currentMemory></domain>"
        self.vm.XMLDesc.side_effect = [xml.format(9961472), xml.format(10485760)]
        with patch.object(app.time, 'sleep') as sleep:
            self.release()
            sleep.assert_called_once()
        self.vm.setMemoryFlags.assert_called_once_with(10485760, 1)
        self.vm.managedSave.assert_called_once()

    def test_kill_during_sampling_restores_only_period(self):
        app.own(self.vm, self.path)
        self.vm.memoryStats.return_value = dict(actual=10485760)
        self.vm.XMLDesc.return_value = "<domain><devices><memballoon model='virtio'/></devices></domain>"
        mem = app.GuestMemory(self.vm, self.path)
        mem.start(0)
        self.vm.setMemoryStatsPeriod.assert_called_once_with(3, 1)
        self.vm.memoryStats.return_value = dict(actual=12582912)
        self.release()
        self.vm.setMemoryStatsPeriod.assert_called_with(0, 1)
        self.vm.setMemoryFlags.assert_not_called()
        self.vm.managedSave.assert_called_once()

    def test_resize_replaces_period_record_once(self):
        app.own(self.vm, self.path)
        mem = app.GuestMemory(self.vm, self.path)
        mem.base = 10485760
        mem.old_period = 15
        mem.remember(False)
        mem.remember(True)
        with patch.object(app.os, 'replace') as replace:
            mem.remember(True)
            replace.assert_not_called()
        self.vm.memoryStats.side_effect = [dict(actual=9961472), dict(actual=10485760)]
        self.vm.XMLDesc.return_value = '<domain><currentMemory>10485760</currentMemory></domain>'
        self.release()
        self.vm.setMemoryStatsPeriod.assert_called_once_with(15, 1)
        self.vm.setMemoryFlags.assert_called_once_with(10485760, 1)
        self.vm.managedSave.assert_called_once()

    def test_bad_memory_record_still_saves(self):
        app.own(self.vm, self.path)
        (self.path / 'balloon').write_text('corrupted')
        with self.assertRaises(ValueError):
            self.release()
        self.vm.managedSave.assert_called_once()

    def test_manager_is_required(self):
        with patch.object(app.subprocess, 'Popen', side_effect=OSError()):
            with self.assertRaises(OSError):
                with app.guarded(self.vm, cfg):
                    self.fail('unguarded launch')
        self.vm.create.assert_not_called()

    def test_launcher_only_passes_uuid(self):
        import io
        from unittest.mock import MagicMock
        guard = MagicMock()
        guard.stdout = io.BytesIO(b'17\n')
        guard.stdin = io.BytesIO()
        def wait():
            self.assertTrue(guard.stdin.closed)
            self.vm.isActive.return_value = False
            return 0
        guard.wait.side_effect = wait
        guard.__enter__.return_value = guard
        with patch.object(app.subprocess, 'Popen', return_value=guard) as start:
            with app.guarded(self.vm, cfg) as owner:
                self.assertIs(owner, self.vm)
            args = start.call_args.args[0]
            self.assertIn('--pipe', args)
            self.assertTrue(any('ExecStopPost=' in a and '--release' in a for a in args))
            self.assertNotIn(cfg['user'], str(args))
            self.assertNotIn(cfg['sha256'], str(args))


class Dialog(unittest.TestCase):
    def test_private_pipe(self):
        import socket
        def child(cmd, **options):
            self.assertNotIn('dummy', str(cmd))
            with socket.socket(fileno=os.dup(options['pass_fds'][0])) as s:
                s.sendall(b'dummy')
            from unittest.mock import MagicMock
            process = MagicMock()
            process.__enter__.return_value.wait.return_value = 0
            return process
        with patch.object(app.subprocess, 'Popen', side_effect=child):
            self.assertEqual(app.prompt(), 'dummy')


if __name__ == '__main__':
    unittest.main()
