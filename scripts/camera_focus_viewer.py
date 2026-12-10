#!/usr/bin/env python3
"""Open the SC233HGS focus view over ADB and restore the tracker on exit."""

import argparse
import re
import shlex
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def select_device(output, requested=None):
    """Only select devices whose ADB state is exactly 'device'."""
    ready = [fields[0] for line in output.splitlines()
             if len(fields := line.split()) >= 2 and fields[1] == 'device']
    if requested:
        if requested not in ready:
            raise RuntimeError(f'ADB device {requested!r} is not ready. Run adb devices -l.')
        return requested
    if len(ready) != 1:
        raise RuntimeError('Connect one ready ADB board, or pass its serial as an argument. '
                           f'Ready devices: {", ".join(ready) or "none"}.')
    return ready[0]


def stop_child(child):
    if child is not None and child.poll() is None:
        child.terminate()
        try:
            child.wait(timeout=5)
        except subprocess.TimeoutExpired:
            child.kill()
            child.wait(timeout=5)


def run_session(adb, ffmpeg, ffplay, port, directory):
    """The host owns forwarding and local children; the helper owns board cleanup."""
    board = None
    child = None
    forwarded = False
    result = 0
    interrupted = False
    board_log = directory / 'board.log'
    stop_signals = (signal.SIGINT, signal.SIGTERM, signal.SIGHUP)

    def request_stop(_signum, _frame):
        nonlocal interrupted
        # Let resource acquisition finish so cleanup can record what it owns.
        interrupted = True

    def check_stop():
        if interrupted:
            raise KeyboardInterrupt

    def command(arguments, *, acquire_forward=False):
        nonlocal forwarded
        completed = subprocess.run(arguments, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                   text=True, timeout=25, start_new_session=True)
        if acquire_forward and completed.returncode == 0:
            forwarded = True
        with (directory / 'setup.log').open('a') as log:
            log.write(f'$ {shlex.join(arguments)}\n{completed.stdout}\nexit={completed.returncode}\n')
        if completed.returncode:
            raise RuntimeError(f'Command failed ({completed.returncode}): {shlex.join(arguments)}. '
                               f'{completed.stdout.strip()}')
        return completed.stdout.strip()

    for signum in stop_signals:
        signal.signal(signum, request_stop)

    try:
        check_stop()
        remote_dir = command(adb + ['shell', '-T', 'mktemp -d /tmp/camera-focus-preview.XXXXXX'])
        check_stop()
        if not re.fullmatch(r'/tmp/camera-focus-preview\.[A-Za-z0-9]+', remote_dir):
            raise RuntimeError(f'Unexpected board temporary path: {remote_dir!r}')
        remote = remote_dir + '/preview.sh'
        helper = Path(__file__).resolve().parent / 'lib' / 'camera_focus_board.sh'
        command(adb + ['push', str(helper), remote])
        check_stop()
        invocation = 'bash ' + shlex.quote(remote)
        command(adb + ['shell', '-T', invocation + ' --check'])
        check_stop()
        # --no-rebind protects an existing forwarding entry owned by someone else.
        command(adb + ['forward', '--no-rebind', f'tcp:{port}', 'tcp:5600'], acquire_forward=True)
        check_stop()
        with board_log.open('wb') as log:
            board = subprocess.Popen(adb + ['shell', '-T', invocation], stdin=subprocess.PIPE,
                                     stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
        next_heartbeat = 0

        def tick():
            nonlocal next_heartbeat
            check_stop()
            if board.poll() is not None:
                raise RuntimeError('Board preview stopped; see board.log.')
            if time.monotonic() >= next_heartbeat:
                board.stdin.write(b'keepalive\n')
                board.stdin.flush()
                next_heartbeat = time.monotonic() + 2
            time.sleep(0.2)

        deadline = time.monotonic() + 30
        while 'PREVIEW_READY' not in board_log.read_text(errors='replace'):
            tick()
            if time.monotonic() > deadline:
                raise RuntimeError('Preview startup timed out; see board.log.')

        stream = f'tcp://127.0.0.1:{port}'
        decode_log = directory / 'decode.log'
        check_stop()
        with decode_log.open('wb') as log:
            child = subprocess.Popen([ffmpeg, '-nostdin', '-hide_banner', '-xerror', '-nostats',
                                      '-progress', 'pipe:1', '-rw_timeout',
                                      '8000000', '-framerate', '60', '-f', 'h264', '-i', stream,
                                      '-vf', 'showinfo', '-frames:v', '30', '-f', 'null', '-'],
                                     stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
                                     start_new_session=True)
        deadline = time.monotonic() + 20
        while child.poll() is None and time.monotonic() < deadline:
            tick()
        check_stop()
        decode_output = decode_log.read_text(errors='replace')
        decoded_sizes = re.findall(r'^\[Parsed_showinfo_\d+ [^\n]*\bn:\s*\d+[^\n]*\bs:(\d+x\d+)\b',
                                   decode_output, re.MULTILINE)
        decoded_frames = re.findall(r'^frame=[ \t]*(\d+)[ \t]*$', decode_output, re.MULTILINE)
        if (child.poll() != 0 or len(decoded_sizes) < 30 or set(decoded_sizes) != {'1920x1200'}
                or decoded_frames[-1:] != ['30']
                or 'progress=end' not in decode_output.splitlines()):
            raise RuntimeError('Could not verify 30 frames at 1920x1200; see decode.log.')

        with (directory / 'viewer.log').open('wb') as log:
            child = subprocess.Popen([ffplay, '-hide_banner', '-nostats', '-autoexit', '-window_title',
                                      f'RK3576 {adb[-1]} camera focus (1920x1200)',
                                      '-x', '1920', '-y', '1200', '-fflags', 'nobuffer', '-flags',
                                      'low_delay', '-framedrop', '-rw_timeout', '8000000',
                                      '-probesize', '32768', '-analyzeduration', '0',
                                      '-framerate', '60', '-f', 'h264', stream],
                                     stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
                                     start_new_session=True)
        print('Verified 30 frames. Viewer open; press Q or close it to restore the tracker.', flush=True)
        while child.poll() is None:
            tick()
        check_stop()
        if child.returncode:
            raise RuntimeError(f'Viewer failed ({child.returncode}); see viewer.log.')
    except KeyboardInterrupt:
        result = 130
        print('\nClosing preview and restoring tracker...', flush=True)
    except (OSError, RuntimeError, subprocess.SubprocessError) as error:
        result = 1
        print(f'Camera preview: {error}', file=sys.stderr)
    finally:
        # Further terminal signals must not interrupt restoration.
        for signum in stop_signals:
            signal.signal(signum, signal.SIG_IGN)
        try:
            stop_child(child)
        except (OSError, subprocess.SubprocessError) as error:
            result = 1
            print(f'Viewer cleanup: {error}', file=sys.stderr)
        try:
            if board is not None:
                try:
                    board.stdin.close()
                except BrokenPipeError:
                    pass
                try:
                    board.wait(timeout=25)
                except subprocess.TimeoutExpired:
                    stop_child(board)
                    raise RuntimeError('Board cleanup timed out. Reconnect and check drone-tracker.service.')
                if board.returncode:
                    raise RuntimeError('Board session or tracker restoration failed; see board.log.')
                print('Board preview cleaned up.', flush=True)
        except (OSError, RuntimeError, subprocess.SubprocessError) as error:
            result = 1
            print(f'Cleanup: {error}', file=sys.stderr)
        finally:
            if forwarded:
                try:
                    command(adb + ['forward', '--remove', f'tcp:{port}'])
                except (OSError, RuntimeError, subprocess.SubprocessError) as error:
                    result = 1
                    print(f'Forward cleanup: {error}', file=sys.stderr)
        print(f'Logs retained in {directory}', flush=True)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('serial', nargs='?', help='ADB serial; omit when exactly one board is ready')
    parser.add_argument('--port', type=int, default=15600, help='Host TCP port (default: 15600)')
    args = parser.parse_args()
    if not 1 <= args.port <= 65535:
        parser.error('--port must be between 1 and 65535')
    try:
        executables = {}
        for name in ('adb', 'ffmpeg', 'ffplay'):
            executables[name] = shutil.which(name)
            if not executables[name]:
                raise RuntimeError(f'Missing host command: {name}. Install it and add it to PATH.')
        devices = subprocess.run([executables['adb'], 'devices'], capture_output=True,
                                 text=True, check=True, timeout=10)
        serial = select_device(devices.stdout, args.serial)
    except (OSError, RuntimeError, subprocess.SubprocessError) as error:
        print(f'Camera preview: {error}', file=sys.stderr)
        return 1
    directory = Path(tempfile.mkdtemp(prefix='camera-focus-'))
    print(f'Board: {serial}. Logs: {directory}', flush=True)
    print('The tracker will pause while this viewer owns the camera.', flush=True)

    return run_session([executables['adb'], '-s', serial], executables['ffmpeg'],
                       executables['ffplay'], args.port, directory)


if __name__ == '__main__':
    sys.exit(main())
