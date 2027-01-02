#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Nested build console mirroring must not block on non-foreground or undrained /dev/tty
# COPYRIGHT:   Copyright 2027 LiberNT
import fcntl
import importlib.util
import os
import pty
import select
import signal
import stat
import subprocess
import sys
import tempfile
import termios
import unittest
from pathlib import Path

SCRIPT = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[3] / 'sdk/cmake/build-with-parallel.py'


def load_module():
    spec = importlib.util.spec_from_file_location('build_with_parallel', SCRIPT)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def attach_pty_session(slave_fd):
    os.setsid()
    fcntl.ioctl(slave_fd, termios.TIOCSCTTY, 0)


def make_fake_cmake(directory, body):
    path = Path(directory) / 'fake_cmake.py'
    path.write_text('#!' + sys.executable + '\n' + body + '\n', encoding='utf-8')
    path.chmod(path.stat().st_mode | stat.S_IXUSR)
    return str(path)


class BuildWithParallelConsoleTests(unittest.TestCase):
    def test_undrained_tty_does_not_block(self):
        master, slave = pty.openpty()
        with tempfile.TemporaryDirectory() as tmp:
            fake = make_fake_cmake(
                tmp,
                'print("start", flush=True)\n'
                'for i in range(1, 2001):\n'
                '    print(f"[{i}/2000] Building object_{i:04d}_" + "x" * 60, flush=True)\n'
                'print("done", flush=True)\n',
            )
            try:
                env = dict(os.environ)
                env.pop('LIBERNT_NESTED_BUILD_MIRROR', None)
                cmd = [sys.executable, str(SCRIPT), fake, '--build', tmp]
                proc = subprocess.Popen(
                    cmd,
                    env=env,
                    stdin=subprocess.DEVNULL,
                    stdout=subprocess.PIPE,
                    stderr=subprocess.PIPE,
                    preexec_fn=lambda: attach_pty_session(slave),
                )
                try:
                    out, err = proc.communicate(timeout=3)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.communicate()
                    self.fail('build-with-parallel.py blocked on an undrained controlling terminal')
                self.assertEqual(proc.returncode, 0, f'stderr={err!r}')
                self.assertIn(b'start', out)
                self.assertIn(b'done', out)
            finally:
                os.close(master)
                os.close(slave)

    def test_background_pgrp_skips_console(self):
        master, slave = pty.openpty()
        try:
            r_fd, w_fd = os.pipe()
            pid = os.fork()
            if pid == 0:
                try:
                    os.close(r_fd)
                    os.close(master)
                    attach_pty_session(slave)
                    fg_pid = os.fork()
                    if fg_pid == 0:
                        os.setpgid(0, 0)
                        signal.signal(signal.SIGTTOU, signal.SIG_IGN)
                        os.tcsetpgrp(slave, os.getpgrp())
                        os.write(w_fd, b'R')
                        os._exit(0)
                    os.waitpid(fg_pid, 0)
                    os.dup2(os.open(os.devnull, os.O_WRONLY), 1)
                    os.environ.pop('LIBERNT_NESTED_BUILD_MIRROR', None)
                    mod = load_module()
                    fds_before = len(os.listdir('/proc/self/fd')) if os.path.isdir('/proc/self/fd') else -1
                    console = mod.open_console()
                    fds_after = len(os.listdir('/proc/self/fd')) if os.path.isdir('/proc/self/fd') else -1
                    leaked = (fds_before >= 0 and fds_after != fds_before)
                    result = b'LEAK' if leaked else (b'NONE' if console is None else b'OPEN')
                    if console is not None:
                        console.close()
                    os.write(w_fd, result)
                finally:
                    os._exit(0)
            os.close(w_fd)
            _, status = os.waitpid(pid, 0)
            data = os.read(r_fd, 64)
            os.close(r_fd)
            self.assertTrue(os.WIFEXITED(status))
            self.assertEqual(data, b'RNONE', f'expected open_console() to return None in background pgrp, got {data!r}')
        finally:
            os.close(master)
            os.close(slave)

    def test_foreground_drained_tty_mirrors(self):
        master, slave = pty.openpty()
        with tempfile.TemporaryDirectory() as tmp:
            fake = make_fake_cmake(
                tmp,
                'print("[1/2] Building foo.c", flush=True)\n'
                'print("warning: test", flush=True)\n',
            )
            try:
                env = dict(os.environ)
                env.pop('LIBERNT_NESTED_BUILD_MIRROR', None)
                cmd = [sys.executable, str(SCRIPT), fake, '--build', tmp]
                proc = subprocess.Popen(
                    cmd,
                    env=env,
                    stdin=subprocess.DEVNULL,
                    stdout=subprocess.PIPE,
                    stderr=subprocess.PIPE,
                    preexec_fn=lambda: attach_pty_session(slave),
                )
                mirrored = bytearray()
                while True:
                    rlist, _, _ = select.select([master], [], [], 0.2)
                    if rlist:
                        try:
                            chunk = os.read(master, 4096)
                            if chunk:
                                mirrored.extend(chunk)
                        except OSError:
                            break
                    if proc.poll() is not None:
                        while select.select([master], [], [], 0.05)[0]:
                            try:
                                chunk = os.read(master, 4096)
                                if not chunk:
                                    break
                                mirrored.extend(chunk)
                            except OSError:
                                break
                        break
                out, err = proc.communicate(timeout=5)
                self.assertEqual(proc.returncode, 0, f'stderr={err!r}')
                tag = ('[' + Path(tmp).name.lstrip('_') + '] warning: test').encode()
                self.assertIn(tag, bytes(mirrored))
                self.assertIn(b'warning: test', out)
                self.assertNotIn(b'[1/2]', out)
            finally:
                os.close(master)
                if slave >= 0:
                    os.close(slave)


    def test_foreground_open_console_sets_nonblock(self):
        master, slave = pty.openpty()
        try:
            r_fd, w_fd = os.pipe()
            pid = os.fork()
            if pid == 0:
                try:
                    os.close(r_fd)
                    os.close(master)
                    attach_pty_session(slave)
                    os.dup2(os.open(os.devnull, os.O_WRONLY), 1)
                    os.environ.pop('LIBERNT_NESTED_BUILD_MIRROR', None)
                    mod = load_module()
                    console = mod.open_console()
                    if console is None:
                        os.write(w_fd, b'NONE')
                    else:
                        flags = fcntl.fcntl(console.fileno(), fcntl.F_GETFL)
                        is_nb = bool(flags & os.O_NONBLOCK)
                        console.close()
                        os.write(w_fd, b'NB' if is_nb else b'BLK')
                finally:
                    os._exit(0)
            os.close(w_fd)
            _, status = os.waitpid(pid, 0)
            data = os.read(r_fd, 64)
            os.close(r_fd)
            self.assertTrue(os.WIFEXITED(status))
            self.assertEqual(data, b'NB', f'expected O_NONBLOCK on open_console(), got {data!r}')
        finally:
            os.close(master)
            os.close(slave)


if __name__ == '__main__':
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(BuildWithParallelConsoleTests)
    res = unittest.TextTestRunner(verbosity=2).run(suite)
    sys.exit(0 if res.wasSuccessful() else 1)
