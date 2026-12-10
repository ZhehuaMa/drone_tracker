"""Exercise the launcher and board helper without camera hardware or installed ADB."""

import importlib.util
import json
import os
from pathlib import Path
import shlex
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import unittest


LAUNCHER = Path(__file__).resolve().parents[1] / 'camera_focus_viewer.py'
SPEC = importlib.util.spec_from_file_location('camera_focus_viewer', LAUNCHER)
VIEWER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(VIEWER)

FAKE_TOOL = r'''
import json, os, pathlib, sys, time
name = pathlib.Path(sys.argv[0]).name
args = sys.argv[1:]
root = pathlib.Path(os.environ['FAKE_ROOT'])
mode = os.environ.get('FAKE_MODE', '')
with (root / 'calls').open('a') as log:
    log.write(json.dumps([name] + args) + '\n')
if name == 'adb':
    if args == ['devices']:
        print('List of devices attached\nboard-one\tdevice')
    elif 'mktemp -d /tmp/camera-focus-preview.XXXXXX' in args:
        print('/tmp/camera-focus-preview.test123')
    elif 'push' in args:
        pass
    elif '--check' in args[-1]:
        if mode == 'preflight-failure':
            sys.exit(3)
    elif 'forward' in args:
        if '--no-rebind' in args and mode == 'occupied-port':
            sys.exit(4)
        if '--no-rebind' in args and mode == 'interrupt-forward':
            (root / 'forward-created').touch()
            time.sleep(0.5)
    else:
        print('PREVIEW_READY', flush=True)
        # Simulate a board session that restores its tracker when stdin closes.
        for line in sys.stdin:
            pass
        (root / 'restored').touch()
        print('TRACKER_RESTORED', flush=True)
        if mode == 'restoration-failure':
            sys.exit(5)
elif name == 'ffmpeg':
    if mode == 'decode-failure':
        sys.exit(6)
    frames = 6 if mode == 'short-stream' else 30
    for frame in range(frames):
        size = '1920x1080' if mode == 'wrong-size' and frame == 29 else '1920x1200'
        print(f'[Parsed_showinfo_0 @ 0x1] n: {frame} pts: {frame} fmt:yuv420p s:{size}')
    print(f'frame={frames}\nprogress=end')
elif name == 'ffplay':
    if mode == 'viewer-failure':
        sys.exit(7)
    if mode == 'interrupt':
        (root / 'viewer-ready').touch()
        time.sleep(30)
'''

FAKE_BOARD_TOOL = r'''
import os, pathlib, sys, time

tool = pathlib.Path(sys.argv[0]).name
args = sys.argv[1:]
root = pathlib.Path(os.environ['FAKE_ROOT'])
mode = os.environ['FAKE_MODE']
state = root / 'tracker-state'
listening = root / 'listening'
with (root / 'calls').open('a') as log:
    log.write(f'{tool} {" ".join(args)}\n')

if tool == 'id':
    print('0')
elif tool == 'media-ctl':
    if args == ['-d', '/dev/media0', '-p']:
        print('m00_b_sc233hgs 0-0030')
    elif args == ['-d', '/dev/media2', '-e', 'rkisp_selfpath']:
        print('/dev/video22' if mode == 'wrong-entity' else '/dev/video23')
    else:
        sys.exit(1)
elif tool == 'v4l2-ctl':
    print("1920/1200 'NV12'" if '--get-fmt-video' in args
          else 'Left 0, Top 0, Width 1920, Height 1200')
elif tool == 'gst-inspect-1.0':
    if args == ['v4l2src'] and mode == 'missing-element':
        sys.exit(1)
elif tool == 'systemctl':
    action = args[0]
    if action == 'is-active':
        active = state.read_text() == 'active'
        if '--quiet' not in args:
            print(state.read_text())
        sys.exit(0 if active else 3)
    state.write_text('active' if action == 'start' else 'inactive')
elif tool == 'timeout':
    os.execvp(args[1], args[1:])
elif tool == 'ss':
    if mode == 'port-check-failure':
        sys.exit(1)
    if listening.exists():
        print('LISTEN')
elif tool == 'fuser':
    sys.exit(1)
elif tool == 'gst-launch-1.0':
    if mode == 'encoder-failure':
        sys.exit(6)
    import signal
    def exit_preview(_signum, _frame):
        listening.unlink()
        sys.exit(0)
    signal.signal(signal.SIGTERM, exit_preview)
    listening.touch()
    time.sleep(30)
'''


class DeviceSelectionTests(unittest.TestCase):
    def test_only_ready_devices_are_selected(self):
        self.assertEqual(VIEWER.select_device('List of devices attached\na offline\nb device\nc unauthorized'), 'b')

    def test_ambiguous_or_missing_selection_is_rejected(self):
        for output in ('', 'a device\nb device'):
            with self.assertRaises(RuntimeError):
                VIEWER.select_device(output)

    def test_explicit_serial_must_be_ready(self):
        self.assertEqual(VIEWER.select_device('a device\nb device', 'b'), 'b')
        with self.assertRaises(RuntimeError):
            VIEWER.select_device('a offline', 'a')


class SessionCleanupTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        for name in ('adb', 'ffmpeg', 'ffplay'):
            executable = self.root / name
            executable.write_text(f'#!{sys.executable}\n' + FAKE_TOOL)
            executable.chmod(0o755)
        self.env = dict(os.environ, PATH=str(self.root), FAKE_ROOT=str(self.root), TMPDIR=str(self.root))

    def run_launcher(self, mode='', extra=()):
        return subprocess.run([sys.executable, str(LAUNCHER), *extra],
                              env=dict(self.env, FAKE_MODE=mode), capture_output=True,
                              text=True, timeout=15)

    def calls(self):
        path = self.root / 'calls'
        return [json.loads(line) for line in path.read_text().splitlines()] if path.exists() else []

    def test_success_restores_and_removes_owned_forward(self):
        result = self.run_launcher()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertTrue((self.root / 'restored').exists())
        self.assertTrue(any('--remove' in call for call in self.calls()))
        self.assertTrue(any(call[0] == 'ffplay' for call in self.calls()))

    def test_failed_preflight_does_not_forward_or_start_capture(self):
        result = self.run_launcher('preflight-failure')
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(any('forward' in call for call in self.calls()))
        self.assertFalse((self.root / 'restored').exists())

    def test_occupied_port_does_not_remove_existing_forward(self):
        result = self.run_launcher('occupied-port')
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(any('--remove' in call for call in self.calls()))
        self.assertFalse((self.root / 'restored').exists())

    def test_decode_and_viewer_failures_still_cleanup(self):
        for mode in ('decode-failure', 'viewer-failure', 'restoration-failure'):
            with self.subTest(mode=mode):
                (self.root / 'restored').unlink(missing_ok=True)
                (self.root / 'calls').unlink(missing_ok=True)
                result = self.run_launcher(mode)
                self.assertNotEqual(result.returncode, 0)
                self.assertTrue((self.root / 'restored').exists())
                self.assertTrue(any('--remove' in call for call in self.calls()))

    def test_rejects_short_or_wrong_size_decode_before_opening_viewer(self):
        for mode in ('short-stream', 'wrong-size'):
            with self.subTest(mode=mode):
                result = self.run_launcher(mode)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('Could not verify 30 frames', result.stderr)
                self.assertFalse(any(call[0] == 'ffplay' for call in self.calls()))

    def test_each_invocation_uploads_a_fresh_helper(self):
        for _ in range(2):
            result = self.run_launcher()
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(sum('mktemp -d /tmp/camera-focus-preview.XXXXXX' in call
                             for call in self.calls()), 2)
        self.assertEqual(sum('push' in call for call in self.calls()), 2)

    def test_missing_dependency_does_not_contact_board(self):
        (self.root / 'ffplay').unlink()
        result = self.run_launcher()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('Missing host command: ffplay', result.stderr)
        self.assertEqual(self.calls(), [])

    def test_termination_closes_board_session(self):
        child = subprocess.Popen([sys.executable, str(LAUNCHER)],
                                 env=dict(self.env, FAKE_MODE='interrupt'),
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.addCleanup(lambda: child.kill() if child.poll() is None else None)
        deadline = time.monotonic() + 10
        while not (self.root / 'viewer-ready').exists() and time.monotonic() < deadline:
            time.sleep(0.05)
        self.assertTrue((self.root / 'viewer-ready').exists())
        child.terminate()
        out, err = child.communicate(timeout=10)
        self.assertEqual(child.returncode, 130, out + err)
        self.assertTrue((self.root / 'restored').exists())
        self.assertTrue(any('--remove' in call for call in self.calls()))

    def test_terminal_interrupt_during_forward_creation_removes_owned_forward(self):
        child = subprocess.Popen([sys.executable, str(LAUNCHER)],
                                 env=dict(self.env, FAKE_MODE='interrupt-forward'),
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                                 start_new_session=True)
        self.addCleanup(lambda: child.kill() if child.poll() is None else None)
        deadline = time.monotonic() + 10
        while not (self.root / 'forward-created').exists() and time.monotonic() < deadline:
            time.sleep(0.01)
        self.assertTrue((self.root / 'forward-created').exists())
        os.killpg(child.pid, signal.SIGINT)
        out, err = child.communicate(timeout=10)
        self.assertEqual(child.returncode, 130, out + err)
        self.assertIn(['adb', '-s', 'board-one', 'forward', '--remove', 'tcp:15600'], self.calls())
        self.assertFalse(any(call[-1].endswith('/preview.sh') and 'shell' in call
                             for call in self.calls()))


class BoardHelperTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        for name in ('id', 'media-ctl', 'v4l2-ctl', 'systemctl', 'timeout', 'ss',
                     'gst-inspect-1.0', 'gst-launch-1.0', 'fuser', 'flock'):
            executable = self.root / name
            executable.write_text(f'#!{sys.executable}\n' + FAKE_BOARD_TOOL)
            executable.chmod(0o755)
        helper = LAUNCHER.parent / 'lib' / 'camera_focus_board.sh'
        model = self.root / 'board-model'
        model.write_bytes(b'HZ-RK3576_WuKong Board\0')
        # Redirect only the hardware identity file and the system lock path.
        self.helper = self.root / helper.name
        self.helper.write_text(helper.read_text().replace('/proc/device-tree/model', shlex.quote(str(model)))
                               .replace('/run/lock/drone-camera-focus.lock',
                                        shlex.quote(str(self.root / 'focus.lock'))))
        self.bash = shutil.which('bash')
        self.env = dict(os.environ, PATH=f'{self.root}{os.pathsep}{os.defpath}', FAKE_ROOT=str(self.root))
        self.state = self.root / 'tracker-state'

    def run_helper(self, mode='', state='active'):
        self.state.write_text(state)
        return subprocess.run([self.bash, str(self.helper)], env=dict(self.env, FAKE_MODE=mode),
                              input='', capture_output=True, text=True, timeout=10)

    def calls(self):
        return (self.root / 'calls').read_text().splitlines()

    def test_preflight_rejects_unsupported_topology_or_missing_dependency(self):
        for mode in ('wrong-entity', 'missing-element', 'port-check-failure'):
            with self.subTest(mode=mode):
                result = self.run_helper(mode)
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(self.state.read_text(), 'active')
                self.assertFalse(any(call.startswith('systemctl ') for call in self.calls()))

    def test_encoder_startup_failure_attempts_tracker_restoration(self):
        result = self.run_helper('encoder-failure')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('TRACKER_RESTORED', result.stdout)
        self.assertEqual(self.state.read_text(), 'active')
        self.assertIn('systemctl stop drone-tracker.service', self.calls())
        self.assertIn('systemctl start drone-tracker.service', self.calls())

    def test_inactive_tracker_is_left_inactive(self):
        result = self.run_helper(state='inactive')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('PREVIEW_READY', result.stdout)
        self.assertEqual(self.state.read_text(), 'inactive')
        self.assertFalse((self.root / 'listening').exists())
        self.assertNotIn('systemctl start drone-tracker.service', self.calls())

    def test_missing_heartbeat_releases_camera_and_restores_tracker(self):
        self.state.write_text('active')
        with subprocess.Popen([self.bash, str(self.helper)], env=dict(self.env, FAKE_MODE=''),
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, text=True) as child:
            try:
                self.assertEqual(child.wait(timeout=18), 0)
            finally:
                if child.poll() is None:
                    child.stdin.close()
                    child.terminate()
            self.assertIn('TRACKER_RESTORED', child.stdout.read())
        self.assertFalse((self.root / 'listening').exists())
        self.assertEqual(self.state.read_text(), 'active')


if __name__ == '__main__':
    unittest.main()
