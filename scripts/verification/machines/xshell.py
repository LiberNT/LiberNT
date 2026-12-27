#!/usr/bin/env python3
# PROJECT:     LiberNT verification kit
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Execute one verification-kit job in a Windows 11 reverse-xshell guest
# COPYRIGHT:   Copyright 2026 LiberNT contributors
"""Run a verification-kit CMD job inside a disposable Windows 11 QEMU guest.

Wire contract:
  python3 machines/xshell.py --job FILE.cmd --kit DIR --results DIR \
      --timeout SECS [--image PATH] [--workdir DIR] [--keep-vm]

The kit and job are packed into a ZIP stream, gzip-compressed, uploaded over the
reverse xshell5 channel in base64 chunks, and extracted below
%USERPROFILE%\\lntkit in the guest. The adapter-generated launcher starts the job
asynchronously so the command channel remains usable while the job runs. Job
stdout, stderr, exit code, status and DONE.TXT are written below the workspace's
RESULTS directory. After completion or timeout the guest workspace is enumerated,
new or modified files are downloaded in chunks, and the completion contract is
checked from the harvested evidence.

Exit codes:
  0  the launcher completion contract completed in the guest, independent of
     the job's own exit status or .status verdict files
  1  the job/launcher started but required completion/result files are missing,
     the job timed out, or the workspace cannot be harvested completely
  2  a host prerequisite is missing, the xshell lane is unavailable, the VM
     cannot be started or reached, or the job never reaches the execution phase

The results directory must be absent or empty. result.json is written for every
run that gets far enough to allocate that directory. Every invocation boots a
fresh qcow2 overlay; there is no implicit VM reuse. --keep-vm leaves that
overlay, monitor socket and lane lock for manual debugging and is intended only
for development. The lock then names the live QEMU PID, so a later adapter run
refuses the lane instead of stealing the kept guest's reverse reconnects.
"""

import argparse
import base64
import datetime
import gzip
import hashlib
import json
import os
import re
import select
import shlex
import shutil
import signal
import socket
import subprocess
import sys
import time
import zipfile
from pathlib import Path

DEFAULT_IMAGE = Path("/home/xor/win11vm/win11-cleanbase.qcow2")
DEFAULT_WORKDIR = Path("/home/xor/reactos/work/xshell-work")
DEFAULT_LANE_LOCK = Path("/home/xor/reactos/work/win11-xshell-lane.lock")
FOREIGN_LANE_LOCKS = (Path("/home/xor/reactos/work/win11-lane.lock"),)
CONCURRENT_LANE_LOCKS = (Path("/home/xor/reactos/work/lnt-guest-lane.lock"),)
MONITOR_PATH = Path("/home/xor/win11vm/mon-w11run.sock")
OVMF_CODE = Path("/usr/share/OVMF/OVMF_CODE_4M.fd")
OVMF_VARS = Path("/usr/share/OVMF/OVMF_VARS_4M.fd")
XSHELL_PORT = 2324
XSHELL_HOST = "127.0.0.1"
REMOTE_ROOT_NAME = "lntkit"
REMOTE_CTRL_NAME = "lntkit-control"
UPLOAD_RAW_CHUNK = 192 * 1024
UPLOAD_ECHO_LINE = 4000
DOWNLOAD_CHUNK = 8 * 1024 * 1024
DOWNLOAD_BATCH_BYTES = 4 * 1024 * 1024
DOWNLOAD_BATCH_FILES = 32
JOB_NAME_RE = re.compile(r"[A-Za-z0-9_][A-Za-z0-9_.-]{0,63}\.cmd\Z", re.IGNORECASE)
WINDOWS_FORBIDDEN = set('<>:"\\|?*')
WINDOWS_RESERVED = {
    "CON",
    "PRN",
    "AUX",
    "NUL",
    *(f"COM{i}" for i in range(1, 10)),
    *(f"LPT{i}" for i in range(1, 10)),
}
REQUIRED_RESULT_FILES = (
    "/RESULTS/DONE.TXT",
    "/RESULTS/job.exitcode",
    "/RESULTS/job.stdout.txt",
    "/RESULTS/job.stderr.txt",
    "/RESULTS/job.status",
    "/RESULTS/launcher.log",
)
ANSI_RE = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]")
FATAL_PATTERNS = {
    "bugcheck": re.compile(
        r"bugcheck|kebugcheckex|\*\*\* STOP|stop 0x[0-9a-f]{8}|fatal system error",
        re.IGNORECASE,
    ),
    "assert": re.compile(r"assertion .{0,60}failed|\bASSERT\b", re.IGNORECASE),
    "pool_corruption": re.compile(
        r"pool corrupt|pool corruption|bad pool|corrupt.*pool|pool header",
        re.IGNORECASE,
    ),
    "sanitizer": re.compile(
        r"ubsan|kcsan|kasan|type-mismatch|uninitializ|use-after-free|data[- ]race",
        re.IGNORECASE,
    ),
    "verifier_stop": re.compile(r"verifier stop|0xc0000421|c0000421", re.IGNORECASE),
}
WARNING_RE = re.compile(r"\bwarning\b|fixme|err:", re.IGNORECASE)


class XshellAdapterError(Exception):
    """Input, prerequisite or execution error with a user-readable message."""


class XshellTimeout(XshellAdapterError):
    pass


class XshellChannelError(XshellAdapterError):
    pass


class IncompleteResults(Exception):
    def __init__(self, missing):
        super().__init__("required completion files missing")
        self.missing = missing


class VmUnreachable(Exception):
    pass


def round_optional(value):
    return None if value is None else round(value, 3)


def sha256_file(path):
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for data in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(data)
    return digest.hexdigest()


def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def process_alive(pid):
    try:
        os.kill(pid, 0)
    except OSError:
        return False
    try:
        stat = Path(f"/proc/{pid}/stat").read_bytes()
        state = stat.rsplit(b") ", 1)[1][:1]
        return state != b"Z"
    except (OSError, IndexError):
        return True


def qemu_processes():
    try:
        proc = subprocess.run(
            ["ps", "-eo", "pid=,comm="], capture_output=True, text=True, check=False
        )
    except OSError:
        return []
    rows = []
    for line in proc.stdout.splitlines():
        parts = line.strip().split(None, 1)
        if len(parts) == 2 and parts[1].startswith("qemu-system"):
            try:
                rows.append((int(parts[0]), parts[1]))
            except ValueError:
                pass
    return rows


def memory_available_mb():
    try:
        for line in Path("/proc/meminfo").read_text().splitlines():
            if line.startswith("MemAvailable:"):
                return int(line.split()[1]) // 1024
    except (OSError, ValueError, IndexError):
        pass
    return 0


def run_checked(command, what, timeout=None):
    try:
        proc = subprocess.run(
            command, capture_output=True, text=True, check=False, timeout=timeout
        )
    except subprocess.TimeoutExpired as exc:
        raise XshellAdapterError(f"{what} timed out after {timeout} seconds") from exc
    except OSError as exc:
        raise XshellAdapterError(f"cannot run {what}: {exc}") from exc
    if proc.returncode:
        detail = (proc.stderr or proc.stdout or "").strip()
        raise XshellAdapterError(f"{what} failed ({proc.returncode}): {detail}")
    return proc


def qemu_img_info(image, backing_chain=False):
    command = ["qemu-img", "info", "--output=json"]
    if backing_chain:
        command.append("--backing-chain")
    command.append(str(image))
    proc = run_checked(command, f"qemu-img info {image}", timeout=15)
    try:
        return json.loads(proc.stdout)
    except json.JSONDecodeError as exc:
        raise XshellAdapterError(f"qemu-img info returned non-JSON for {image}") from exc


def find_tool(name):
    path = shutil.which(name)
    if path:
        return path
    for directory in ("/usr/sbin", "/sbin", "/usr/local/sbin"):
        candidate = Path(directory) / name
        if candidate.is_file() and os.access(candidate, os.X_OK):
            return str(candidate)
    raise XshellAdapterError(f"required host tool missing: {name}")


def lock_pid_live(lock_path):
    try:
        text = lock_path.read_text(encoding="ascii", errors="replace")
    except OSError:
        return False, None, "unreadable"
    match = re.search(r"^pid=([0-9]+)$", text, re.MULTILINE)
    if not match:
        return False, None, "no-numeric-pid"
    pid = int(match.group(1))
    return process_alive(pid), pid, f"pid={pid}"


def foreign_lane_locks():
    return [path for path in FOREIGN_LANE_LOCKS if path.exists() or path.is_symlink()]


def concurrent_lane_locks():
    return [path for path in CONCURRENT_LANE_LOCKS if path.exists() or path.is_symlink()]


class XshellLaneLock:
    def __init__(self, path):
        self.path = path
        self.token = f"xshell-{os.getpid()}-{time.monotonic_ns()}"
        self.qemu_pid = None
        self.acquired = False

    def text(self, pid):
        return (
            "tag=xshell\n"
            f"token={self.token}\n"
            f"pid={pid}\n"
            f"adapter_pid={os.getpid()}\n"
            f"started={datetime.datetime.now(datetime.timezone.utc).isoformat()}\n"
        )

    def acquire(self):
        for _attempt in range(2):
            try:
                fd = os.open(self.path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
            except FileExistsError as exc:
                live, _pid, detail = lock_pid_live(self.path)
                if live:
                    raise XshellAdapterError(
                        f"Windows 11 xshell lane lock is live: {self.path} ({detail})"
                    ) from exc
                if detail != "no-numeric-pid":
                    try:
                        self.path.unlink()
                        continue
                    except FileNotFoundError:
                        continue
                    except OSError as unlink_error:
                        raise XshellAdapterError(
                            f"cannot remove stale xshell lane lock {self.path}: {unlink_error}"
                        ) from unlink_error
                raise XshellAdapterError(
                    f"Windows 11 xshell lane lock is malformed or foreign: {self.path}"
                ) from exc
            except OSError as exc:
                raise XshellAdapterError(f"cannot create lane lock {self.path}: {exc}") from exc
            try:
                with os.fdopen(fd, "w", encoding="ascii") as handle:
                    handle.write(self.text(os.getpid()))
                self.acquired = True
                return
            except OSError as exc:
                try:
                    os.close(fd)
                except OSError:
                    pass
                raise XshellAdapterError(f"cannot write lane lock {self.path}: {exc}") from exc
        raise XshellAdapterError(f"Windows 11 xshell lane lock changed while acquiring: {self.path}")

    def adopt_qemu(self, qemu_pid):
        if not self.acquired:
            return
        self.qemu_pid = qemu_pid
        temporary = self.path.with_name(self.path.name + ".tmp")
        try:
            temporary.write_text(self.text(qemu_pid), encoding="ascii")
            os.replace(temporary, self.path)
        except OSError:
            try:
                temporary.unlink(missing_ok=True)
            except OSError:
                pass

    def release(self, keep=False):
        if not self.acquired:
            return
        if keep:
            return
        try:
            text = self.path.read_text(encoding="ascii", errors="replace")
            if f"token={self.token}" in text:
                self.path.unlink()
        except FileNotFoundError:
            pass
        except OSError:
            pass
        self.acquired = False


class Transcript:
    def __init__(self, path, start):
        self.path = path
        self.start = start
        self.handle = path.open("w", encoding="utf-8", errors="replace", buffering=1)

    def event(self, message):
        elapsed = time.monotonic() - self.start
        self.handle.write(f"[+{elapsed:9.3f}] {message}\n")

    def command(self, kind, timeout, output):
        encoded_len = len(output.encode("utf-8", errors="replace"))
        self.event(f"{kind} timeout={timeout:.3f} response_bytes={encoded_len}")
        if output:
            self.handle.write("----- response begin -----\n")
            self.handle.write(output)
            if not output.endswith("\n"):
                self.handle.write("\n")
            self.handle.write("----- response end -----\n")

    def close(self):
        try:
            self.handle.close()
        except OSError:
            pass


class ReverseXshell:
    def __init__(self, host=XSHELL_HOST, port=XSHELL_PORT):
        self.host = host
        self.port = port
        self.listener = socket.socket()
        self.listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        try:
            self.listener.bind((host, port))
            self.listener.listen(4)
            self.listener.setblocking(False)
        except OSError:
            self.listener.close()
            raise
        self.conn = None
        self.buf = bytearray()
        self.banner = None
        self.invalid_connections = 0

    @staticmethod
    def _is_terminator(stripped):
        if stripped == b"===EOF===":
            return True
        token = stripped.split(b" ", 1)[0]
        return token.startswith(b"XSHELL") and b"-DONE" in token

    def accept_until(self, deadline, alive=None):
        while True:
            if alive is not None and not alive():
                raise VmUnreachable("QEMU exited before the reverse xshell channel connected")
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise XshellTimeout("no guest reverse xshell connection before the boot deadline")
            try:
                ready, _w, _x = select.select([self.listener], [], [], min(1.0, remaining))
            except InterruptedError:
                continue
            if not ready:
                continue
            try:
                conn, _addr = self.listener.accept()
            except (BlockingIOError, InterruptedError):
                continue
            conn.setblocking(True)
            buf = bytearray()
            banner_deadline = time.monotonic() + 5
            while b"\n" not in buf and time.monotonic() < banner_deadline:
                try:
                    ready, _w, _x = select.select(
                        [conn], [], [], max(0.0, banner_deadline - time.monotonic())
                    )
                    if ready:
                        data = conn.recv(4096)
                        if not data:
                            break
                        buf += data
                except (OSError, InterruptedError):
                    break
            newline = buf.find(b"\n")
            banner = bytes(buf[: newline + 1]) if newline >= 0 else bytes(buf)
            if banner.startswith(b"XSHELL"):
                self.conn = conn
                self.buf = bytearray(buf[newline + 1 :]) if newline >= 0 else bytearray()
                self.banner = banner
                return banner
            self.invalid_connections += 1
            try:
                conn.close()
            except OSError:
                pass

    def reconnect(self, deadline, alive=None):
        """Drop the current connection and wait for a fresh guest connection.

        The guest xshell5 client loops forever and reconnects after every
        disconnect — including the disconnect caused by a guest reboot, which
        is how driver-verifier jobs get their channel back. Guest workspace
        state persists in the overlay across the reboot, so polling resumes
        exactly where it stopped.
        """
        if self.conn is not None:
            try:
                self.conn.close()
            except OSError:
                pass
        self.conn = None
        self.buf = bytearray()
        return self.accept_until(deadline, alive=alive)

    def _fill(self, deadline):
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise XshellTimeout("reverse xshell read deadline expired")
            try:
                ready, _w, _x = select.select([self.conn], [], [], min(1.0, remaining))
            except InterruptedError:
                continue
            except OSError as exc:
                raise XshellChannelError(f"cannot poll reverse xshell: {exc}") from exc
            if not ready:
                continue
            try:
                data = self.conn.recv(65536)
            except InterruptedError:
                continue
            except OSError as exc:
                raise XshellChannelError(f"cannot read reverse xshell output: {exc}") from exc
            if not data:
                raise XshellChannelError("guest connection closed while reading output")
            self.buf += data
            return

    def readline(self, deadline):
        while True:
            newline = self.buf.find(b"\n")
            if newline >= 0:
                line = bytes(self.buf[: newline + 1])
                del self.buf[: newline + 1]
                return line
            self._fill(deadline)

    def _resync_after_timeout(self):
        drain_deadline = time.monotonic() + 10
        try:
            while time.monotonic() < drain_deadline:
                line = self.readline(drain_deadline)
                if self._is_terminator(line.rstrip(b"\r\n")):
                    return True
        except (XshellTimeout, XshellChannelError, OSError):
            pass
        try:
            if self.conn is not None:
                self.conn.close()
        except OSError:
            pass
        self.conn = None
        return False

    def exchange(self, command, timeout):
        if self.conn is None:
            raise XshellChannelError("reverse xshell is not connected")
        if isinstance(command, str):
            try:
                command = command.encode("ascii")
            except UnicodeEncodeError as exc:
                raise XshellChannelError("xshell protocol commands must be ASCII") from exc
        deadline = time.monotonic() + timeout
        try:
            self.conn.sendall(command + b"\n")
        except OSError as exc:
            raise XshellChannelError(f"cannot write to reverse xshell: {exc}") from exc
        out = b""
        try:
            while True:
                try:
                    line = self.readline(deadline)
                except XshellTimeout as exc:
                    raise XshellTimeout(
                        f"xshell response timeout after {timeout:.1f}s"
                    ) from exc
                stripped = line.rstrip(b"\r\n")
                if self._is_terminator(stripped):
                    break
                out += line
        except XshellTimeout:
            self._resync_after_timeout()
            raise
        return out.decode("utf-8", errors="replace")

    def b64cmd(self, batch_text, timeout):
        if isinstance(batch_text, str):
            batch_text = batch_text.encode("ascii")
        return self.exchange("B64:" + base64.b64encode(batch_text).decode("ascii"), timeout)

    def ps64(self, script_text, timeout):
        if isinstance(script_text, str):
            script_text = script_text.encode("ascii")
        return self.exchange("PS64:" + base64.b64encode(script_text).decode("ascii"), timeout)

    def close(self):
        for obj in (self.conn, self.listener):
            if obj is not None:
                try:
                    obj.close()
                except OSError:
                    pass
        self.conn = None

    def __enter__(self):
        return self

    def __exit__(self, *_exc):
        self.close()
        return False


def validate_windows_component(relative):
    for component in relative.parts:
        if not component or component in (".", ".."):
            raise XshellAdapterError(f"unsafe Windows path component in {relative}")
        try:
            component.encode("ascii")
        except UnicodeEncodeError as exc:
            raise XshellAdapterError(
                f"kit file names must be ASCII for the xshell transfer protocol: {relative}"
            ) from exc
        if any(ord(ch) < 32 or ch in WINDOWS_FORBIDDEN for ch in component):
            raise XshellAdapterError(f"kit file name is not valid on Windows: {relative}")
        if component.endswith((" ", ".")):
            raise XshellAdapterError(f"kit file name ends in a space or period on Windows: {relative}")
        stem = component.split(".", 1)[0].upper()
        if stem in WINDOWS_RESERVED:
            raise XshellAdapterError(f"kit file name is reserved on Windows: {relative}")


def validate_ascii_job(job):
    try:
        data = job.read_bytes()
    except OSError as exc:
        raise XshellAdapterError(f"cannot read job file {job}: {exc}") from exc
    try:
        data.decode("ascii")
    except UnicodeDecodeError as exc:
        raise XshellAdapterError(f"job file must contain ASCII cmd text: {job}") from exc
    return sha256_bytes(data), len(data)


def scan_kit(job, kit):
    files = {}
    directories = set()
    seen = {}

    def register(relative, kind, source):
        validate_windows_component(relative)
        posix = relative.as_posix()
        key = posix.lower()
        if key in seen:
            raise XshellAdapterError(
                f"case-insensitive Windows name collision: {seen[key]} and {posix}"
            )
        seen[key] = posix
        if kind == "directory":
            directories.add(posix)
        else:
            size = source.stat().st_size
            files[posix] = {
                "source": source,
                "size": size,
                "sha256": sha256_file(source),
            }

    for root, dirnames, filenames in os.walk(kit):
        dirnames.sort()
        filenames.sort()
        root_path = Path(root)
        for dirname in list(dirnames):
            path = root_path / dirname
            relative = path.relative_to(kit)
            if path.is_symlink():
                raise XshellAdapterError(f"kit symlinks are not copied into guests: {path}")
            if len(relative.parts) == 1 and dirname.lower() == "results":
                raise XshellAdapterError("kit root must not contain RESULTS: the adapter owns that wire directory")
            register(relative, "directory", path)
        for filename in filenames:
            path = root_path / filename
            relative = path.relative_to(kit)
            if path.is_symlink() or not path.is_file():
                raise XshellAdapterError(f"unsupported or symbolic kit entry: {path}")
            if len(relative.parts) == 1 and filename.lower() in ("launcher.cmd", "results"):
                raise XshellAdapterError(
                    f"kit root must not contain {filename}: the adapter owns that wire name"
                )
            register(relative, "file", path)

    job_key = job.name.lower()
    matching = [rel for rel in files if rel.lower() == job_key and "/" not in rel]
    job_hash, job_size = validate_ascii_job(job)
    if matching:
        rel = matching[0]
        if files[rel]["sha256"] != job_hash:
            raise XshellAdapterError(f"kit already contains a different root file named {job.name}")
    else:
        register(Path(job.name), "file", job)
        files[job.name]["sha256"] = job_hash
        files[job.name]["size"] = job_size

    total = sum(meta["size"] for meta in files.values())
    if total >= 4 * 1024 * 1024 * 1024:
        raise XshellAdapterError("kit is too large for the ZIP extraction path used in the guest")
    return {
        "files": files,
        "directories": sorted(directories),
        "total_size": total,
        "job_sha256": job_hash,
        "job_size": job_size,
    }


def create_kit_archive(scan, workdir):
    zip_path = workdir / "xshell-kit.zip"
    gzip_path = workdir / "xshell-kit.zip.gz"
    for path in (zip_path, gzip_path):
        path.unlink(missing_ok=True)
    try:
        with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_STORED, allowZip64=True) as archive:
            for rel in scan["directories"]:
                archive.writestr(rel.rstrip("/") + "/", b"")
            for rel, meta in sorted(scan["files"].items()):
                archive.write(meta["source"], rel)
        zip_sha256 = sha256_file(zip_path)
        zip_size = zip_path.stat().st_size
        with (
            zip_path.open("rb") as source,
            gzip_path.open("wb") as raw_output,
            gzip.GzipFile(
                filename="", mode="wb", fileobj=raw_output, compresslevel=6, mtime=0
            ) as compressed,
        ):
            shutil.copyfileobj(source, compressed, 1024 * 1024)
        gzip_size = gzip_path.stat().st_size
        zip_path.unlink(missing_ok=True)
    except (OSError, zipfile.BadZipFile) as exc:
        raise XshellAdapterError(f"cannot create kit transfer archive: {exc}") from exc
    return {
        "zip_path": zip_path,
        "gzip_path": gzip_path,
        "zip_size": zip_size,
        "zip_sha256": zip_sha256,
        "gzip_size": gzip_size,
    }


def launcher_text(job_name):
    lines = [
        "@echo off",
        "setlocal EnableExtensions DisableDelayedExpansion",
        'set "ROOT=%USERPROFILE%\\lntkit"',
        'set "RES=%ROOT%\\RESULTS"',
        'if not exist "%RES%" mkdir "%RES%" >nul 2>&1',
        '>"%RES%\\launcher.log" echo XSHELL_LAUNCHER_BEGIN %DATE% %TIME%',
        f'>>"%RES%\\launcher.log" echo XSHELL_JOB {job_name}',
        'ver >"%RES%\\ver.txt" 2>&1',
        'whoami >"%RES%\\whoami.txt" 2>&1',
        'whoami /groups >"%RES%\\whoami-groups.txt" 2>&1',
        f'if not exist "%ROOT%\\{job_name}" goto missing_job',
        'cd /d "%ROOT%"',
        "if errorlevel 1 goto bad_root",
        '>>"%RES%\\launcher.log" echo XSHELL_JOB_BEGIN %DATE% %TIME%',
        f'call "%ROOT%\\{job_name}" >"%RES%\\job.stdout.txt" 2>"%RES%\\job.stderr.txt"',
        'set "RC=%ERRORLEVEL%"',
        '>>"%RES%\\launcher.log" echo XSHELL_JOB_RC=%RC%',
        "goto finish",
        ":missing_job",
        'set "RC=2"',
        f'>>"%RES%\\launcher.log" echo XSHELL_JOB_MISSING {job_name}',
        "goto finish",
        ":bad_root",
        'set "RC=2"',
        '>>"%RES%\\launcher.log" echo XSHELL_ROOT_UNREACHABLE',
        ":finish",
        '>"%RES%\\job.exitcode" echo %RC%',
        'if "%RC%"=="0" (',
        '>"%RES%\\job.status" echo EXIT_ZERO',
        ") else (",
        '>"%RES%\\job.status" echo FAILED',
        ")",
        '>>"%RES%\\launcher.log" echo XSHELL_DONE %DATE% %TIME%',
        '>"%RES%\\DONE.TXT" echo DONE',
        "exit /b %RC%",
    ]
    return "\r\n".join(lines) + "\r\n"


def create_overlay(base_image, overlay):
    overlay.unlink(missing_ok=True)
    info = qemu_img_info(base_image)
    image_format = info.get("format")
    if image_format != "qcow2":
        raise XshellAdapterError(f"Windows 11 base image must be qcow2: {base_image}")
    command = [
        "qemu-img",
        "create",
        "-q",
        "-f",
        "qcow2",
        "-F",
        "qcow2",
        "-b",
        str(base_image),
        str(overlay),
        "64G",
    ]
    run_checked(command, "qemu-img create Windows 11 overlay", timeout=30)
    overlay_info = qemu_img_info(overlay)
    backing = overlay_info.get("full-backing-filename") or overlay_info.get("backing-filename")
    if not backing:
        raise XshellAdapterError("created Windows 11 overlay has no backing file")
    if Path(backing).resolve() != base_image.resolve():
        raise XshellAdapterError(
            f"created overlay backing mismatch: {backing!r}, expected {str(base_image)!r}"
        )
    return overlay_info


def payload_args():
    """Optional read/write FAT payload drive, attached when XSHELL_PAYLOAD_IMAGE
    names an existing host image. Used to deliver large trees (e.g. the LiberNT
    system32 set) at block-device speed instead of reverse-xshell upload."""
    image = os.environ.get("XSHELL_PAYLOAD_IMAGE", "").strip()
    if not image or not Path(image).exists():
        return []
    # IDE has no read-only hard-disk mode in QEMU ("Block node is read-only"
    # at startup); snapshot=on gives the same protection — guest writes land
    # in a throwaway temporary overlay, the host image is never modified.
    return ["-drive", f"file={image},if=ide,format=raw,media=disk,snapshot=on"]


def build_qemu_command(overlay, vars_copy, serial, monitor, pidfile, memory, smp):
    return [
        "qemu-system-x86_64",
        "-machine",
        "q35,accel=kvm",
        # enable S3: q35 ships with it disabled (disable_s3 defaults set),
        # and the power lane needs a sleep state the platform can actually
        # enter — qemu implements the S3 wake through the cmos resume path
        # and honors the RTC alarm pwrtest programs, so the whole cycle
        # runs hands-free inside one VM lifetime
        "-global",
        "ICH9-LPC.disable_s3=0",
        "-cpu",
        "host",
        "-smp",
        str(smp),
        "-m",
        str(memory),
        "-drive",
        f"if=pflash,format=raw,unit=0,file={OVMF_CODE},readonly=on",
        "-drive",
        f"if=pflash,format=raw,unit=1,file={vars_copy}",
        "-device",
        "qemu-xhci,id=xhci",
        "-device",
        "usb-tablet",
        "-drive",
        f"file={overlay},if=ide,format=qcow2,media=disk",
        *payload_args(),
        "-netdev",
        "user,id=n0,net=10.0.2.0/24",
        "-device",
        "e1000,netdev=n0,mac=52:54:00:12:34:65,id=net0",
        "-netdev",
        "user,id=n1,net=10.0.3.0/24",
        "-device",
        "e1000,netdev=n1,mac=52:54:00:12:34:66,id=net1",
        "-display",
        "none",
        "-monitor",
        f"unix:{monitor},server,nowait",
        "-serial",
        f"file:{serial}",
        "-pidfile",
        str(pidfile),
        "-daemonize",
    ]


def qemu_pid_matches(pid, pidfile):
    try:
        argv = Path(f"/proc/{pid}/cmdline").read_bytes().split(b"\0")
    except OSError:
        return False
    return bool(argv) and b"qemu-system" in argv[0] and str(pidfile).encode() in argv


def wait_pid_exit(pid, seconds):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if not process_alive(pid):
            return True
        time.sleep(0.15)
    return not process_alive(pid)


def read_until_prompt(sock, timeout=3.0):
    end = time.monotonic() + timeout
    data = b""
    while time.monotonic() < end:
        if b"(qemu)" in data:
            return data, True
        try:
            ready, _w, _x = select.select([sock], [], [], max(0.05, end - time.monotonic()))
        except InterruptedError:
            continue
        if not ready:
            break
        try:
            chunk = sock.recv(4096)
        except (OSError, TimeoutError):
            break
        if not chunk:
            break
        data += chunk
    return data, False


def monitor_exchange(monitor, command, timeout=3.0):
    try:
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sock:
            sock.settimeout(timeout)
            sock.connect(str(monitor))
            greeting, _found = read_until_prompt(sock, timeout)
            sock.sendall(command.encode("ascii") + b"\n")
            response, found = read_until_prompt(sock, timeout)
            return {
                "ok": found or bool(response) or command == "quit",
                "greeting": greeting.decode("utf-8", errors="replace"),
                "response": response.decode("utf-8", errors="replace"),
            }
    except OSError as exc:
        return {"ok": False, "error": str(exc), "greeting": "", "response": ""}


def monitor_can_connect(monitor):
    try:
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sock:
            sock.settimeout(0.5)
            sock.connect(str(monitor))
            return True
    except OSError:
        return False


def stop_guest(pid, monitor, graceful, pidfile):
    if not process_alive(pid):
        return "already-exited"
    if not qemu_pid_matches(pid, pidfile):
        return "owner-mismatch-no-signal"
    actions = []
    if graceful:
        probe = monitor_exchange(monitor, "system_powerdown", timeout=1.5)
        if probe.get("ok"):
            actions.append("system_powerdown")
            if wait_pid_exit(pid, 3):
                return "+".join(actions) + ":exited"
    probe = monitor_exchange(monitor, "quit", timeout=1.5)
    if probe.get("ok"):
        actions.append("monitor_quit")
        if wait_pid_exit(pid, 2.5):
            return "+".join(actions) + ":exited"
    if not qemu_pid_matches(pid, pidfile):
        return "+".join(actions) + ":owner-lost-no-signal"
    try:
        os.kill(pid, signal.SIGTERM)
        actions.append("sigterm")
    except OSError:
        pass
    if wait_pid_exit(pid, 1.2):
        return "+".join(actions) + ":exited"
    if not qemu_pid_matches(pid, pidfile):
        return "+".join(actions) + ":owner-lost-no-signal"
    try:
        os.kill(pid, signal.SIGKILL)
        actions.append("sigkill")
    except OSError:
        pass
    wait_pid_exit(pid, 0.8)
    return "+".join(actions) + (":exited" if not process_alive(pid) else ":still-running")


def start_guest(command, pidfile, launch_log):
    pidfile.unlink(missing_ok=True)
    with launch_log.open("wb") as output:
        try:
            proc = subprocess.run(
                command,
                stdout=output,
                stderr=subprocess.STDOUT,
                timeout=15,
                check=False,
            )
        except (OSError, subprocess.TimeoutExpired) as exc:
            raise XshellAdapterError(f"QEMU did not start: {exc}") from exc
    if proc.returncode:
        try:
            detail = launch_log.read_text(errors="replace").strip()
        except OSError:
            detail = ""
        raise XshellAdapterError(f"QEMU did not start ({proc.returncode}): {detail}")
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        try:
            pid = int(pidfile.read_text().strip())
            if qemu_pid_matches(pid, pidfile):
                break
        except (OSError, ValueError):
            time.sleep(0.1)
    else:
        raise XshellAdapterError("QEMU started but its pidfile/process ownership is missing")
    try:
        Path(f"/proc/{pid}/oom_score_adj").write_text("1000\n")
    except OSError:
        pass
    return pid


def remaining_seconds(deadline):
    return deadline - time.monotonic()


def timeout_for(deadline, requested, what):
    remaining = remaining_seconds(deadline)
    if remaining <= 0:
        raise XshellTimeout(f"no time remains for {what}")
    return max(0.1, min(requested, remaining))


def control_init_script():
    return f"""$ErrorActionPreference = 'Stop'
$ctrl = Join-Path $env:USERPROFILE '{REMOTE_CTRL_NAME}'
if (Test-Path -LiteralPath $ctrl) {{ Remove-Item -LiteralPath $ctrl -Recurse -Force }}
[IO.Directory]::CreateDirectory($ctrl) | Out-Null
Write-Output 'CONTROL-INIT-OK'
"""


def upload_chunk_batch(encoded_chunk, sequence):
    # Each chunk lands in its own sequence-named file written with overwrite
    # semantics, which makes the batch idempotent: after a response timeout the
    # sender may retransmit the same chunk blindly, because a partial or
    # complete previous execution is simply replaced. The guest extraction
    # concatenates the sequence-sorted chunk files. Appending to one shared
    # payload file, the previous design, could not recover from a lost
    # response: a retransmission would double-append and corrupt the archive.
    lines = ["@echo off"]
    target = "%USERPROFILE%\\" + REMOTE_CTRL_NAME + "\\chunk-%04d.b64" % sequence
    first_line = True
    for offset in range(0, len(encoded_chunk), UPLOAD_ECHO_LINE):
        piece = encoded_chunk[offset : offset + UPLOAD_ECHO_LINE]
        redirection = ">" if first_line else ">>"
        first_line = False
        lines.append(f'echo {piece} {redirection}"{target}"')
    lines.append("echo XSHELL_CHUNK_OK")
    return "\r\n".join(lines) + "\r\n"


def chunk_size_script(sequence):
    return (
        "$ctrl = Join-Path $env:USERPROFILE '" + REMOTE_CTRL_NAME + "'\n"
        "$f = Join-Path $ctrl 'chunk-%04d.b64'\n"
        "if (Test-Path -LiteralPath $f) { Write-Output ('CHUNKSIZE ' + (Get-Item -LiteralPath $f).Length) }"
        " else { Write-Output 'CHUNKSIZE 0' }\n"
    ) % sequence


def extract_payload_script(expected_sha256, expected_files):
    return f"""$ErrorActionPreference = 'Stop'
$ctrl = Join-Path $env:USERPROFILE '{REMOTE_CTRL_NAME}'
$root = Join-Path $env:USERPROFILE '{REMOTE_ROOT_NAME}'
$gz = Join-Path $ctrl 'payload.gz'
$zip = Join-Path $ctrl 'payload.zip'
$enc = [Text.Encoding]::ASCII
$chunks = Get-ChildItem -LiteralPath $ctrl -Filter 'chunk-*.b64' | Sort-Object Name
if ($chunks.Count -eq 0) {{ throw 'no upload chunk files present' }}
$c = (($chunks | ForEach-Object {{ [IO.File]::ReadAllText($_.FullName, $enc) }}) -join '') -replace '\\s',''
$packed = [Convert]::FromBase64String($c)
[IO.File]::WriteAllBytes($gz, $packed)
$instream = [IO.File]::OpenRead($gz)
try {{
  $gzip = New-Object System.IO.Compression.GzipStream($instream, [System.IO.Compression.CompressionMode]::Decompress)
  try {{
    $output = [IO.File]::Create($zip)
    try {{ $gzip.CopyTo($output) }} finally {{ $output.Close() }}
  }} finally {{ $gzip.Close() }}
}} finally {{ $instream.Close() }}
$hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $zip).Hash.ToLowerInvariant()
if ($hash -ne '{expected_sha256}') {{ throw "payload hash mismatch: $hash" }}
if (Test-Path -LiteralPath $root) {{ Remove-Item -LiteralPath $root -Recurse -Force }}
[IO.Directory]::CreateDirectory($root) | Out-Null
Add-Type -AssemblyName System.IO.Compression.FileSystem
[System.IO.Compression.ZipFile]::ExtractToDirectory($zip, $root)
$count = @(Get-ChildItem -LiteralPath $root -Recurse -File -Force).Count
if ($count -ne {expected_files}) {{ throw "extracted file count mismatch: $count" }}
Remove-Item -LiteralPath $chunks.FullName -Force -ErrorAction SilentlyContinue
Remove-Item -LiteralPath $gz -Force -ErrorAction SilentlyContinue
Remove-Item -LiteralPath $zip -Force -ErrorAction SilentlyContinue
Write-Output "UPLOAD-EXTRACT-OK files=$count sha256=$hash"
"""


def install_launcher_script(launcher_bytes):
    encoded = base64.b64encode(launcher_bytes).decode("ascii")
    return f"""$ErrorActionPreference = 'Stop'
$ctrl = Join-Path $env:USERPROFILE '{REMOTE_CTRL_NAME}'
[IO.Directory]::CreateDirectory($ctrl) | Out-Null
$bytes = [Convert]::FromBase64String('{encoded}')
$launcher = Join-Path $ctrl 'launcher.cmd'
[IO.File]::WriteAllBytes($launcher, $bytes)
Write-Output "LAUNCHER-READY bytes=$($bytes.Length)"
"""


def start_job_script():
    return f"""$ErrorActionPreference = 'Stop'
$launcher = Join-Path (Join-Path $env:USERPROFILE '{REMOTE_CTRL_NAME}') 'launcher.cmd'
if (!(Test-Path -LiteralPath $launcher)) {{ throw 'launcher missing' }}
$arg = '/c "' + $launcher + '"'
$p = Start-Process -FilePath "$env:WINDIR\\System32\\cmd.exe" -ArgumentList $arg -WindowStyle Hidden -PassThru
$pidFile = Join-Path (Join-Path $env:USERPROFILE '{REMOTE_CTRL_NAME}') 'job.pid'
[IO.File]::WriteAllText($pidFile, [string]$p.Id)
Write-Output "JOB-STARTED pid=$($p.Id)"
"""


def poll_job_script():
    return f"""$ErrorActionPreference = 'Stop'
$res = Join-Path (Join-Path $env:USERPROFILE '{REMOTE_ROOT_NAME}') 'RESULTS'
function Test-FileSize($path) {{
  if (Test-Path -LiteralPath $path) {{ return (Get-Item -LiteralPath $path).Length }}
  return 0
}}
$done = Test-Path -LiteralPath (Join-Path $res 'DONE.TXT')
$launcher = Test-Path -LiteralPath (Join-Path $res 'launcher.log')
$stdout = Test-FileSize (Join-Path $res 'job.stdout.txt')
$stderr = Test-FileSize (Join-Path $res 'job.stderr.txt')
Write-Output "JOB-POLL done=$done launcher=$launcher stdout_bytes=$stdout stderr_bytes=$stderr"
"""


def enumerate_script():
    return f"""$ErrorActionPreference = 'Stop'
$rootItem = Get-Item -LiteralPath (Join-Path $env:USERPROFILE '{REMOTE_ROOT_NAME}')
$rootPath = $rootItem.FullName
if ($rootPath.EndsWith('\\')) {{ $rootPrefix = $rootPath }} else {{ $rootPrefix = $rootPath + '\\' }}
function Get-Sha256Hex($path) {{
  $sha = [System.Security.Cryptography.SHA256]::Create()
  $fs = New-Object System.IO.FileStream($path, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, [System.IO.FileShare]::ReadWrite)
  try {{
    $hash = $sha.ComputeHash($fs)
  }} finally {{
    $fs.Close()
    $sha.Dispose()
  }}
  return [System.BitConverter]::ToString($hash).Replace('-','').ToLowerInvariant()
}}
Get-ChildItem -LiteralPath $rootPath -Recurse -File -Force | ForEach-Object {{
  $full = $_.FullName
  if ($full.StartsWith($rootPrefix)) {{ $rel = $full.Substring($rootPrefix.Length) }} else {{ $rel = $_.Name }}
  $rel = $rel.Replace('\\','/')
  $p64 = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($rel))
  $h = 'ERROR'
  try {{ $h = Get-Sha256Hex $full }} catch {{ $h = 'ERROR' }}
  Write-Output ("FILE " + $p64 + " " + $_.Length + " " + $h)
}}
Write-Output 'ENUM-END'
"""


def download_chunk_script(relative_path, offset, maximum):
    path64 = base64.b64encode(relative_path.encode("utf-8")).decode("ascii")
    return f"""$ErrorActionPreference = 'Stop'
$root = Join-Path $env:USERPROFILE '{REMOTE_ROOT_NAME}'
$rel = [Text.Encoding]::UTF8.GetString([Convert]::FromBase64String('{path64}'))
$path = $root
foreach ($part in $rel.Split('/')) {{ $path = Join-Path $path $part }}
$fs = New-Object System.IO.FileStream($path, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, [System.IO.FileShare]::ReadWrite)
try {{
  $fs.Position = {offset}
  $want = [int64]{maximum}
  $remaining = $fs.Length - $fs.Position
  if ($remaining -lt 0) {{ throw 'negative remaining length' }}
  if ($want -gt $remaining) {{ $want = $remaining }}
  $buf = New-Object byte[] ([int]$want)
  $read = 0
  while ($read -lt $want) {{
    $n = $fs.Read($buf, [int]$read, [int]($want - $read))
    if ($n -le 0) {{ break }}
    $read += $n
  }}
  [Console]::Out.WriteLine("DLCHUNK {offset} $read " + [Convert]::ToBase64String($buf, 0, [int]$read))
}} finally {{
  $fs.Close()
}}
"""


def initialize_control(xs, deadline, transcript):
    last_error = None
    for attempt in range(1, 4):
        timeout = timeout_for(deadline, 20, "control directory initialization")
        try:
            out = xs.ps64(control_init_script(), timeout)
        except XshellTimeout as exc:
            last_error = exc
            transcript.command(f"PS64 control-init (attempt {attempt})", timeout, "(timeout)")
            if xs.conn is None:
                transcript.event("control-init timed out before the first response; waiting for xshell reconnect")
                xs.reconnect(deadline)
            else:
                transcript.event("control-init timed out but was resynchronised; retrying the idempotent probe")
            continue
        transcript.command(f"PS64 control-init (attempt {attempt})", timeout, out)
        if "CONTROL-INIT-OK" in out:
            return
        raise XshellChannelError("guest control directory initialization failed: " + out[-240:])
    raise XshellChannelError("guest control directory initialization did not answer after 3 attempts") from last_error


def upload_payload_archive(xs, archive, file_count, deadline, transcript):
    initialize_control(xs, deadline, transcript)
    chunks = 0
    with archive["gzip_path"].open("rb") as source:
        while True:
            data = source.read(UPLOAD_RAW_CHUNK)
            if not data:
                break
            encoded = base64.b64encode(data).decode("ascii")
            sequence = chunks + 1
            batch = upload_chunk_batch(encoded, sequence)
            # overwrite-idempotency makes retransmission safe, so a response
            # timeout is recovered rather than aborting the multi-minute
            # upload: verify the landed byte count, then skip or resend.
            attempts = 0
            while True:
                attempts += 1
                timeout = timeout_for(deadline, 45, f"upload chunk {sequence}")
                try:
                    out = xs.b64cmd(batch, timeout)
                except XshellTimeout:
                    out = ""
                except XshellChannelError as exc:
                    # the guest xshell client loops forever and reconnects —
                    # proven across full reboots in driver jobs — so a dropped
                    # connection mid-upload is recoverable exactly like a lost
                    # response: reconnect, verify the landed bytes, resend.
                    transcript.event(f"channel dropped at chunk {sequence} ({exc}); reconnecting")
                    xs.reconnect(deadline)
                    out = ""
                transcript.command(f"B64 upload-chunk-{sequence} (attempt {attempts})", timeout, out or "(timeout)")
                if "XSHELL_CHUNK_OK" in out:
                    break
                verify_timeout = timeout_for(deadline, 20, f"chunk {sequence} size verification")
                try:
                    verify = xs.ps64(chunk_size_script(sequence), verify_timeout)
                except XshellTimeout:
                    verify = ""
                transcript.command(f"PS64 verify-chunk-{sequence}", verify_timeout, verify or "(timeout)")
                landed = -1
                for line in verify.splitlines():
                    stripped = line.strip()
                    if stripped.startswith("CHUNKSIZE "):
                        try:
                            landed = int(stripped.split()[1])
                        except (IndexError, ValueError):
                            landed = -1
                if landed == len(encoded):
                    break
                if attempts >= 4:
                    raise XshellChannelError(
                        f"guest upload chunk {sequence} failed after {attempts} attempts "
                        f"(landed {landed} of {len(encoded)} base64 bytes)"
                    )
            chunks += 1
    if chunks == 0:
        raise XshellAdapterError("compressed kit archive is empty")
    script = extract_payload_script(archive["zip_sha256"], file_count)
    requested = max(120, min(600, 30 + archive["gzip_size"] // (1024 * 1024) * 2))
    # extraction is idempotent — it only reads the sequenced chunk files and
    # rewrites the payload outputs — so a lost response may be retried like
    # the chunks themselves; the win11 lane dropped this response in flight
    # after a perfectly healthy upload (measured 2026-12-25).
    out = ""
    for attempt in (1, 2, 3):
        timeout = timeout_for(deadline, requested, "payload decompression and extraction")
        try:
            out = xs.ps64(script, timeout)
        except XshellTimeout:
            out = ""
        except XshellChannelError as exc:
            transcript.event(f"channel dropped during extraction ({exc}); reconnecting")
            xs.reconnect(deadline)
            out = ""
        transcript.command(f"PS64 extract-payload (attempt {attempt})", timeout, out or "(timeout)")
        if "UPLOAD-EXTRACT-OK" in out:
            break
    if "UPLOAD-EXTRACT-OK" not in out:
        raise XshellChannelError("guest payload extraction failed: " + out[-500:])
    return chunks


def install_launcher(xs, job_name, deadline, transcript):
    launcher = launcher_text(job_name).encode("ascii")
    timeout = timeout_for(deadline, 20, "launcher installation")
    out = xs.ps64(install_launcher_script(launcher), timeout)
    transcript.command("PS64 install-launcher", timeout, out)
    if "LAUNCHER-READY" not in out:
        raise XshellChannelError("guest launcher installation failed: " + out[-300:])
    return launcher


def start_guest_job(xs, deadline, transcript):
    timeout = timeout_for(deadline, 20, "job start")
    out = xs.ps64(start_job_script(), timeout)
    transcript.command("PS64 start-job", timeout, out)
    if "JOB-STARTED" not in out:
        raise XshellChannelError("guest job did not start: " + out[-400:])


def stop_job_script():
    return f"""
$pidFile = Join-Path (Join-Path $env:USERPROFILE '{REMOTE_CTRL_NAME}') 'job.pid'
$requested = $false
$jobProcess = 0
if (Test-Path -LiteralPath $pidFile -PathType Leaf) {{
  $pidText = (Get-Content -LiteralPath $pidFile -ErrorAction SilentlyContinue | Select-Object -First 1)
  if ($pidText -match '^[0-9]+$') {{
    $jobProcess = [int]$pidText
    $requested = $true
    $taskkillOutput = & taskkill.exe /PID $jobProcess /T /F 2>&1 | Out-String
  }}
}}
if ($jobProcess -gt 0) {{ Start-Sleep -Milliseconds 500 }}
$alive = $false
if ($jobProcess -gt 0) {{
  try {{
    $process = Get-Process -Id $jobProcess -ErrorAction Stop
    $alive = -not $process.HasExited
  }} catch {{
    $alive = $false
  }}
}}
Write-Output ("JOB-STOP requested=" + $requested + " alive=" + $alive + " pid=" + $jobProcess)
"""


def stop_guest_job(xs, deadline, transcript):
    timeout = timeout_for(deadline, 20, "job stop")
    out = xs.ps64(stop_job_script(), timeout)
    transcript.command("PS64 stop-job", timeout, out)
    if "JOB-STOP" not in out:
        raise XshellChannelError("guest job stop request failed: " + out[-300:])
    return {
        "requested": "requested=True" in out,
        "alive": "alive=True" in out,
        "output": out[-300:],
    }


def poll_guest_job(xs, deadline, transcript, alive=None):
    seen_launcher = False
    last_output = ""
    polls = 0
    reconnects = 0
    while True:
        remaining = remaining_seconds(deadline)
        if remaining <= 0:
            return {
                "done": False,
                "timeout": True,
                "seen_launcher": seen_launcher,
                "polls": polls,
                "reconnects": reconnects,
                "last_output": last_output[-500:],
            }
        try:
            timeout = timeout_for(deadline, 20, "job status poll")
            out = xs.ps64(poll_job_script(), timeout)
        except XshellTimeout as exc:
            polls += 1
            last_output = f"poll {polls} timed out and was resynchronised: {exc}"
            transcript.event(last_output)
            continue
        except XshellChannelError as exc:
            if alive is not None and not alive():
                raise
            reconnects += 1
            last_output = (
                f"channel dropped during poll {polls + 1} ({exc}); "
                "waiting for the guest to reconnect — expected across a verifier reboot"
            )
            transcript.event(last_output)
            xs.reconnect(deadline, alive=alive)
            transcript.event("reverse xshell reconnected after guest reboot")
            continue
        polls += 1
        last_output = out
        transcript.command(f"PS64 poll-job-{polls}", timeout, out)
        if "launcher=True" in out:
            seen_launcher = True
        if "done=True" in out:
            return {
                "done": True,
                "timeout": False,
                "seen_launcher": True,
                "polls": polls,
                "reconnects": reconnects,
                "last_output": out[-500:],
            }
        time.sleep(min(2.0, max(0.0, remaining_seconds(deadline))))


def parse_remote_manifest(output):
    entries = {}
    ended = False
    for line in output.splitlines():
        if line == "ENUM-END":
            ended = True
            continue
        if not line.startswith("FILE "):
            continue
        parts = line.split()
        if len(parts) != 4:
            continue
        try:
            relative = base64.b64decode(parts[1], validate=True).decode("utf-8")
            size = int(parts[2], 10)
        except (ValueError, UnicodeDecodeError) as exc:
            raise XshellChannelError(f"remote workspace manifest line is invalid: {line[:160]!r}") from exc
        if not relative or relative.startswith(("/", "\\")) or "\\" in relative:
            raise XshellChannelError(f"remote workspace manifest path is invalid: {relative!r}")
        pieces = relative.split("/")
        if any(piece in ("", ".", "..") for piece in pieces):
            raise XshellChannelError(f"remote workspace manifest path is unsafe: {relative!r}")
        entries[relative] = {"size": size, "sha256": parts[3].lower()}
    if not ended:
        raise XshellChannelError("remote workspace enumeration did not reach ENUM-END")
    return entries


def enumerate_remote_workspace(xs, deadline, transcript):
    requested = 180
    timeout = timeout_for(deadline, requested, "remote workspace enumeration")
    out = xs.ps64(enumerate_script(), timeout)
    transcript.command("PS64 enumerate-workspace", timeout, out)
    return parse_remote_manifest(out)


def safe_harvest_path(harvest_dir, relative):
    pieces = relative.split("/")
    if any(piece in ("", ".", "..") for piece in pieces):
        raise XshellChannelError(f"unsafe harvest path: {relative!r}")
    if any(piece.startswith(("/", "\\")) or ":" in piece for piece in pieces):
        raise XshellChannelError(f"unsafe harvest path component: {relative!r}")
    return harvest_dir.joinpath(*pieces)


def download_batch_script(relatives):
    path_rows = ",\n".join(
        "  '" + base64.b64encode(relative.encode("utf-8")).decode("ascii") + "'"
        for relative in relatives
    )
    return f"""$ErrorActionPreference = 'Continue'
$root = Join-Path $env:USERPROFILE '{REMOTE_ROOT_NAME}'
$paths = @(
{path_rows}
)
foreach ($p64 in $paths) {{
  try {{
    $rel = [Text.Encoding]::UTF8.GetString([Convert]::FromBase64String($p64))
    $path = $root
    foreach ($part in $rel.Split('/')) {{ $path = Join-Path $path $part }}
    $fs = New-Object System.IO.FileStream($path, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, [System.IO.FileShare]::ReadWrite)
    try {{
      $length = $fs.Length
      if ($length -gt 2147483647) {{ throw 'file is too large for a memory download' }}
      $bytes = New-Object byte[] ([int]$length)
      $read = 0
      while ($read -lt $length) {{
        $n = $fs.Read($bytes, [int]$read, [int]($length - $read))
        if ($n -le 0) {{ throw 'file truncated during download' }}
        $read += $n
      }}
    }} finally {{
      $fs.Close()
    }}
    $encoded = [Convert]::ToBase64String($bytes)
    if ($encoded.Length -eq 0) {{ $encoded = '-' }}
    Write-Output ("DLFILE " + $p64 + " " + $length + " " + $encoded)
  }} catch {{
    $message64 = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($_.Exception.Message))
    Write-Output ("DLERROR " + $p64 + " " + $message64)
  }}
}}
Write-Output 'DLBATCH-END'
"""


def decode_remote_path64(value):
    try:
        return base64.b64decode(value, validate=True).decode("utf-8")
    except (ValueError, UnicodeDecodeError) as exc:
        raise XshellChannelError("download batch returned an invalid path encoding") from exc


def parse_download_batch_output(output, expected_relatives):
    expected = set(expected_relatives)
    rows = {}
    errors = {}
    ended = False
    for line in output.splitlines():
        if line == "DLBATCH-END":
            ended = True
            continue
        if line.startswith("DLFILE "):
            parts = line.split(" ", 3)
            if len(parts) != 4:
                raise XshellChannelError("download batch returned a malformed DLFILE line")
            relative = decode_remote_path64(parts[1])
            if relative not in expected:
                raise XshellChannelError(f"download batch returned unexpected path {relative!r}")
            try:
                size = int(parts[2], 10)
                payload = parts[3].strip()
                data = b"" if payload == "-" else base64.b64decode(payload, validate=True)
            except (ValueError, TypeError) as exc:
                raise XshellChannelError(f"download batch returned invalid data for {relative}") from exc
            if len(data) != size:
                raise XshellChannelError(
                    f"download batch length mismatch for {relative}: got {len(data)}, header says {size}"
                )
            rows[relative] = data
            continue
        if line.startswith("DLERROR "):
            parts = line.split(" ", 2)
            if len(parts) != 3:
                raise XshellChannelError("download batch returned a malformed DLERROR line")
            relative = decode_remote_path64(parts[1])
            if relative not in expected:
                raise XshellChannelError(f"download batch returned an error for unexpected path {relative!r}")
            try:
                message = base64.b64decode(parts[2], validate=True).decode("utf-8", errors="replace")
            except ValueError:
                message = "unparseable guest error"
            errors[relative] = message
    if not ended:
        raise XshellChannelError("download batch did not reach DLBATCH-END")
    missing = [relative for relative in expected_relatives if relative not in rows and relative not in errors]
    if missing:
        raise XshellChannelError("download batch omitted paths: " + ", ".join(missing[:4]))
    return rows, errors


def redact_download_batch_output(output):
    lines = []
    for line in output.splitlines():
        if line.startswith("DLFILE "):
            parts = line.split(" ", 3)
            if len(parts) == 4:
                lines.append(
                    f"DLFILE {parts[1]} {parts[2]} <base64 chars={len(parts[3].strip())}>"
                )
                continue
        lines.append(line)
    return "\n".join(lines) + ("\n" if output.endswith("\n") else "")


def download_remote_batch(xs, relatives, total_size, deadline, transcript):
    if not relatives:
        return {}, {}
    requested = max(30, 20 + (total_size // (1024 * 1024)) * 10)
    timeout = timeout_for(deadline, requested, "batched file download")
    out = xs.ps64(download_batch_script(relatives), timeout)
    transcript.command(
        f"PS64 download-batch files={len(relatives)} bytes={total_size}",
        timeout,
        redact_download_batch_output(out),
    )
    return parse_download_batch_output(out, relatives)


def write_harvest_bytes(relative, data, size, expected_sha256, local):
    if len(data) != size:
        raise XshellChannelError(
            f"downloaded length mismatch for {relative}: got {len(data)}, enumerated {size}"
        )
    digest = hashlib.sha256(data).hexdigest()
    if digest != expected_sha256:
        raise XshellChannelError(f"downloaded file hash mismatch for {relative}")
    try:
        local.parent.mkdir(parents=True, exist_ok=True)
        local.write_bytes(data)
    except OSError as exc:
        raise XshellAdapterError(f"cannot write harvested file {local}: {exc}") from exc
    return {"size": size, "sha256": digest, "chunks": 1 if size else 0}


def redact_download_output(output):
    lines = []
    for line in output.splitlines():
        if line.startswith("DLCHUNK "):
            parts = line.split(" ", 3)
            if len(parts) == 4:
                lines.append(
                    f"DLCHUNK {parts[1]} {parts[2]} <base64 chars={len(parts[3].strip())}>"
                )
                continue
        lines.append(line)
    return "\n".join(lines) + ("\n" if output.endswith("\n") else "")


def download_remote_file(xs, relative, size, expected_sha256, local, deadline, transcript):
    local.parent.mkdir(parents=True, exist_ok=True)
    if size == 0:
        local.write_bytes(b"")
        digest = sha256_file(local)
        if digest != expected_sha256:
            raise XshellChannelError(f"downloaded empty file hash mismatch for {relative}")
        return {"size": 0, "sha256": digest, "chunks": 0}
    chunks = 0
    with local.open("wb") as output:
        offset = 0
        while offset < size:
            want = min(DOWNLOAD_CHUNK, size - offset)
            timeout = timeout_for(deadline, 90, f"download {relative} at {offset}")
            out = xs.ps64(download_chunk_script(relative, offset, want), timeout)
            transcript.command(
                f"PS64 download-{relative}-{offset}", timeout, redact_download_output(out)
            )
            marker = None
            for line in out.splitlines():
                if line.startswith("DLCHUNK "):
                    marker = line
            if marker is None:
                raise XshellChannelError(f"download of {relative} returned no DLCHUNK marker: {out[-240:]}")
            parts = marker.split(" ", 3)
            if len(parts) != 4:
                raise XshellChannelError(f"download of {relative} returned a malformed DLCHUNK marker")
            try:
                actual_offset = int(parts[1], 10)
                actual_length = int(parts[2], 10)
                data = base64.b64decode(parts[3].strip(), validate=True)
            except (ValueError, TypeError) as exc:
                raise XshellChannelError(f"download of {relative} returned invalid chunk data") from exc
            if actual_offset != offset or actual_length != len(data) or len(data) != want:
                raise XshellChannelError(
                    f"download of {relative} returned offset/length {actual_offset}/{actual_length}, expected {offset}/{want}"
                )
            output.write(data)
            offset += len(data)
            chunks += 1
    digest = sha256_file(local)
    if digest != expected_sha256:
        try:
            local.unlink()
        except OSError:
            pass
        raise XshellChannelError(f"downloaded file hash mismatch for {relative}")
    return {"size": size, "sha256": digest, "chunks": chunks}


def harvest_workspace(xs, scan, harvest_dir, manifest_output, deadline, transcript):
    remote_entries = enumerate_remote_workspace(xs, deadline, transcript)
    original = {
        rel.lower(): {"path": rel, "size": meta["size"], "sha256": meta["sha256"]}
        for rel, meta in scan["files"].items()
    }
    errors = []
    wanted = []
    harvest_dir.mkdir(parents=True, exist_ok=True)
    for relative, remote in sorted(remote_entries.items(), key=lambda row: row[0].lower()):
        key = relative.lower()
        before = original.get(key)
        if remote["sha256"] == "error":
            errors.append({"path": "/" + relative, "error": "remote SHA256 enumeration failed"})
            continue
        if before is not None and before["size"] == remote["size"] and before["sha256"] == remote["sha256"]:
            continue
        wanted.append({"relative": relative, "remote": remote, "before": before})

    downloaded_rows = {}
    download_errors = {}
    batch_groups = []
    batch_group = []
    batch_size = 0
    large = []

    def flush_batch():
        nonlocal batch_group, batch_size
        if batch_group:
            batch_groups.append(batch_group)
            batch_group = []
            batch_size = 0

    for item in wanted:
        size = item["remote"]["size"]
        if size == 0:
            continue
        if size <= DOWNLOAD_BATCH_BYTES:
            if (
                batch_group
                and (batch_size + size > DOWNLOAD_BATCH_BYTES or len(batch_group) >= DOWNLOAD_BATCH_FILES)
            ):
                flush_batch()
            batch_group.append(item)
            batch_size += size
        else:
            large.append(item)
    flush_batch()

    def store_bytes(item, data):
        relative = item["relative"]
        remote = item["remote"]
        downloaded_rows[relative] = write_harvest_bytes(
            relative,
            data,
            remote["size"],
            remote["sha256"],
            safe_harvest_path(harvest_dir, relative),
        )

    def store_chunked(item):
        relative = item["relative"]
        remote = item["remote"]
        try:
            downloaded_rows[relative] = download_remote_file(
                xs,
                relative,
                remote["size"],
                remote["sha256"],
                safe_harvest_path(harvest_dir, relative),
                deadline,
                transcript,
            )
        except XshellAdapterError as exc:
            download_errors[relative] = str(exc)

    for group in batch_groups:
        relatives = [item["relative"] for item in group]
        group_size = sum(item["remote"]["size"] for item in group)
        try:
            data_rows, remote_errors = download_remote_batch(
                xs, relatives, group_size, deadline, transcript
            )
        except XshellAdapterError as exc:
            transcript.event(
                f"batched harvest failed for {len(group)} files; falling back to per-file downloads: {exc}"
            )
            for item in group:
                store_chunked(item)
            continue
        for item in group:
            relative = item["relative"]
            if relative in remote_errors:
                download_errors[relative] = remote_errors[relative]
                continue
            try:
                store_bytes(item, data_rows[relative])
            except XshellAdapterError as exc:
                download_errors[relative] = str(exc)

    for item in wanted:
        relative = item["relative"]
        if item["remote"]["size"] == 0:
            try:
                store_bytes(item, b"")
            except XshellAdapterError as exc:
                download_errors[relative] = str(exc)

    for item in large:
        store_chunked(item)

    entries = []
    for item in wanted:
        relative = item["relative"]
        remote = item["remote"]
        before = item["before"]
        if relative in download_errors:
            errors.append({"path": "/" + relative, "error": download_errors[relative]})
            continue
        downloaded = downloaded_rows.get(relative)
        if downloaded is None:
            errors.append({"path": "/" + relative, "error": "file was not downloaded"})
            continue
        entries.append(
            {
                "path": "/" + relative,
                "state": "new" if before is None else "modified",
                "size": downloaded["size"],
                "sha256": downloaded["sha256"],
                "chunks": downloaded["chunks"],
            }
        )
    seen = {rel.lower() for rel in remote_entries}
    deleted = sorted("/" + meta["path"] for key, meta in original.items() if key not in seen)
    document = {"format": 1, "entries": entries, "deleted": deleted, "errors": errors}
    manifest_output.write_text(json.dumps(document, indent=2) + "\n", encoding="utf-8")
    return document


def result_file_state(entries):
    paths = {entry["path"].lower(): entry for entry in entries}
    missing = [path for path in REQUIRED_RESULT_FILES if path.lower() not in paths]
    return paths, missing


def parse_job_exit_code(harvest_dir):
    results = harvest_dir / "RESULTS"
    if not results.is_dir():
        return None
    candidates = [
        path for path in results.iterdir() if path.is_file() and path.name.lower() == "job.exitcode"
    ]
    if not candidates:
        return None
    try:
        return int(candidates[0].read_bytes().replace(b"\x00", b"").strip())
    except (OSError, ValueError):
        return None


def collect_status_files(harvest_dir):
    rows = {}
    if not harvest_dir.is_dir():
        return rows
    for path in sorted(harvest_dir.rglob("*")):
        if not path.is_file() or path.suffix.lower() != ".status":
            continue
        try:
            rows[str(path.relative_to(harvest_dir))] = (
                path.read_bytes().replace(b"\x00", b"").decode("utf-8", errors="replace").strip()
            )
        except OSError:
            rows[str(path.relative_to(harvest_dir))] = "<unreadable>"
    return rows


def summarize_log(path):
    empty = {
        "line_count": 0,
        "tail_lines": [],
        "fatal_counts": {name: 0 for name in FATAL_PATTERNS},
        "warning_or_error_lines": 0,
    }
    try:
        text = path.read_bytes().decode("utf-8", errors="replace")
    except OSError:
        return empty
    text = ANSI_RE.sub("", text)
    lines = text.splitlines()
    fatal_counts = {name: 0 for name in FATAL_PATTERNS}
    warning_count = 0
    for line in lines:
        for name, pattern in FATAL_PATTERNS.items():
            if pattern.search(line):
                fatal_counts[name] += 1
        if WARNING_RE.search(line):
            warning_count += 1
    return {
        "line_count": len(lines),
        "tail_lines": [line[:240] for line in lines[-32:]],
        "fatal_counts": fatal_counts,
        "warning_or_error_lines": warning_count,
    }


def file_sha256_map(results_dir, harvest_dir):
    mapping = {}
    for path in sorted(harvest_dir.rglob("*")) if harvest_dir.is_dir() else []:
        if path.is_file():
            rel = path.relative_to(results_dir).as_posix()
            try:
                mapping[rel] = sha256_file(path)
            except OSError:
                mapping[rel] = "<unreadable>"
    for name in ("serial.log", "xshell-console.log"):
        path = results_dir / name
        if path.is_file():
            mapping[name] = sha256_file(path)
    return dict(sorted(mapping.items()))


def write_result(results_dir, result):
    result["schema_version"] = 1
    result["written_utc"] = datetime.datetime.now(datetime.timezone.utc).isoformat()
    temporary = results_dir / ".result.json.tmp"
    target = results_dir / "result.json"
    temporary.write_text(json.dumps(result, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    os.replace(temporary, target)


def prepare_results_dir(path):
    if path.exists() and not path.is_dir():
        raise XshellAdapterError(f"results path exists and is not a directory: {path}")
    path.mkdir(parents=True, exist_ok=True)
    try:
        next(path.iterdir())
    except StopIteration:
        return
    raise XshellAdapterError(f"results directory must be empty or absent: {path}")


def env_int(name, default):
    try:
        return int(os.environ.get(name, str(default)), 10)
    except ValueError:
        return default


def parse_args(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--job", type=Path, required=True)
    parser.add_argument("--kit", type=Path, required=True)
    parser.add_argument("--results", type=Path, required=True)
    parser.add_argument("--timeout", type=int, required=True)
    parser.add_argument(
        "--image",
        type=Path,
        default=Path(os.environ.get("XSHELL_BASE_IMAGE", str(DEFAULT_IMAGE))),
    )
    parser.add_argument("--workdir", type=Path, default=DEFAULT_WORKDIR)
    parser.add_argument("--keep-vm", action="store_true")
    parser.add_argument("--memory", type=int, default=env_int("XSHELL_MEM", 3072))
    parser.add_argument("--smp", type=int, default=env_int("XSHELL_SMP", 2))
    args = parser.parse_args(argv)
    args.job = args.job.expanduser().resolve()
    args.kit = args.kit.expanduser().resolve()
    args.results = args.results.expanduser().resolve()
    args.image = args.image.expanduser().resolve()
    args.workdir = args.workdir.expanduser().resolve()
    return args


def initial_result(args):
    return {
        "status": "running",
        "exit_code": None,
        "boot_seconds": None,
        "connect_seconds": None,
        "evidence_paths": {},
        "sha256": {},
        "serial_tail_summary": {
            "line_count": 0,
            "tail_lines": [],
            "fatal_counts": {name: 0 for name in FATAL_PATTERNS},
            "warning_or_error_lines": 0,
        },
        "console_tail_summary": {
            "line_count": 0,
            "tail_lines": [],
            "fatal_counts": {name: 0 for name in FATAL_PATTERNS},
            "warning_or_error_lines": 0,
        },
        "job": str(args.job),
        "kit": str(args.kit),
        "image": str(args.image),
        "workdir": str(args.workdir),
        "results_dir": str(args.results),
        "timeout_seconds": args.timeout,
        "memory_mb": args.memory,
        "smp": args.smp,
        "keep_vm": args.keep_vm,
        "qemu_command": [],
        "qemu_command_shell": "",
        "job_exit_code": None,
        "job_status_files": {},
        "errors": [],
        "notes": [],
    }


def validate_prerequisites(args):
    if not JOB_NAME_RE.fullmatch(args.job.name):
        raise XshellAdapterError(
            "job file name must be a simple ASCII .cmd name usable in a batch command"
        )
    if args.job.name.lower() == "launcher.cmd":
        raise XshellAdapterError("launcher.cmd is reserved for machine adapter launchers")
    if not args.job.is_file():
        raise XshellAdapterError(f"job file missing: {args.job}")
    if not args.kit.is_dir():
        raise XshellAdapterError(f"kit directory missing: {args.kit}")
    for tool in ("qemu-system-x86_64", "qemu-img"):
        find_tool(tool)
    if not args.image.is_file():
        raise XshellAdapterError(
            f"Windows 11 image missing: {args.image}; pass --image or restore the reverse-xshell image"
        )
    if not OVMF_CODE.is_file() or not OVMF_VARS.is_file():
        raise XshellAdapterError("OVMF 4M firmware files are missing under /usr/share/OVMF")
    if not Path("/dev/kvm").exists():
        raise XshellAdapterError("/dev/kvm is missing; the Windows 11 lane requires KVM")
    if not os.access("/dev/kvm", os.R_OK | os.W_OK):
        raise XshellAdapterError("/dev/kvm is not readable/writable by this user")
    if args.timeout < 10:
        raise XshellAdapterError("--timeout must be at least 10 seconds")
    if args.memory < 1024 or args.memory > 4096:
        raise XshellAdapterError("--memory must be between 1024 and 4096 MiB (4096 is the lane maximum)")
    if args.smp < 1 or args.smp > 4:
        raise XshellAdapterError("--smp must be between 1 and 4 on this shared validation host")
    if "," in str(args.workdir) or "," in str(args.results):
        raise XshellAdapterError("workdir/results paths containing commas are unsupported by QEMU")
    available = memory_available_mb()
    if available < args.memory + 1536:
        raise XshellAdapterError(
            f"only {available} MiB memory available; refusing to start a {args.memory} MiB VM"
        )
    running = qemu_processes()
    if len(running) >= 2:
        detail = ", ".join(f"{pid}:{comm}" for pid, comm in running[:4])
        raise XshellAdapterError(f"two or more QEMU VMs are already running; refusing a third ({detail})")
    lane_lock = Path(os.environ.get("XSHELL_LANE_LOCK", str(DEFAULT_LANE_LOCK)))
    if not lane_lock.parent.is_dir():
        raise XshellAdapterError(f"xshell lane lock directory missing: {lane_lock.parent}")
    return lane_lock, running


def write_json_file(path, document):
    path.write_text(json.dumps(document, indent=2) + "\n", encoding="utf-8")


def copy_static_evidence(args, workdir, launcher_bytes, include_workdir=True):
    try:
        shutil.copyfile(args.job, args.results / args.job.name)
    except OSError:
        pass
    if launcher_bytes:
        try:
            (args.results / "xshell-launcher.cmd").write_bytes(launcher_bytes)
        except OSError:
            pass
    if not include_workdir:
        return
    for source, name in (
        (workdir / "xshell-origin-manifest.json", "kit-origin-manifest.json"),
        (workdir / "xshell-qemu-launch.log", "qemu-launch.log"),
        (workdir / "xshell-serial.log", "serial.log"),
        (workdir / "xshell-console.log", "xshell-console.log"),
        (workdir / "xshell-monitor-probe.txt", "monitor-probe.txt"),
    ):
        if source.is_file():
            try:
                shutil.copyfile(source, args.results / name)
            except OSError:
                pass


def run_job(args, result):
    lane_lock_path, other_qemu = validate_prerequisites(args)
    if other_qemu:
        result["notes"].append(
            "one foreign QEMU VM was present and left untouched: "
            + ", ".join(f"{pid}:{comm}" for pid, comm in other_qemu[:2])
        )
    overlay = args.workdir / "xshell-overlay.qcow2"
    vars_copy = args.workdir / "xshell-OVMF_VARS.fd"
    serial = args.workdir / "xshell-serial.log"
    pidfile = args.workdir / "xshell-qemu.pid"
    launch_log = args.workdir / "xshell-qemu-launch.log"
    transcript_path = args.workdir / "xshell-console.log"
    monitor_probe_path = args.workdir / "xshell-monitor-probe.txt"
    origin_manifest_path = args.workdir / "xshell-origin-manifest.json"
    harvest_dir = args.results / "harvested"
    harvest_manifest = args.results / "harvest-manifest.json"
    monitor = MONITOR_PATH
    lock = XshellLaneLock(lane_lock_path)
    pid = None
    xs = None
    transcript = None
    launcher_bytes = b""
    qemu_started_monotonic = None
    job_started = False
    keep_lock = False
    lane_owned = False
    try:
        foreign_locks = foreign_lane_locks()
        if foreign_locks:
            raise XshellAdapterError(
                "foreign VM lane lock present: " + ", ".join(str(path) for path in foreign_locks)
            )
        other_locks = concurrent_lane_locks()
        if other_locks:
            result["notes"].append(
                "concurrent non-xshell VM lane lock observed: "
                + ", ".join(str(path) for path in other_locks)
            )
        result["host_qemu_count_before_start"] = len(other_qemu)
        lock.acquire()
        lane_owned = True
        result["scratch_owned"] = True
        args.workdir.mkdir(parents=True, exist_ok=True)
        for path in (overlay, vars_copy, serial, pidfile, launch_log, transcript_path, monitor_probe_path, origin_manifest_path):
            if path.exists() or path.is_symlink():
                path.unlink()
        if monitor.exists() or monitor.is_symlink():
            if monitor_can_connect(monitor):
                raise XshellAdapterError(f"foreign QEMU monitor is live at {monitor}")
            try:
                monitor.unlink()
            except OSError as exc:
                raise XshellAdapterError(f"cannot remove stale monitor socket {monitor}: {exc}") from exc
        scan = scan_kit(args.job, args.kit)
        origin_document = {
            "format": 1,
            "files": {
                "/" + rel: {"size": meta["size"], "sha256": meta["sha256"]}
                for rel, meta in sorted(scan["files"].items())
            },
            "directories": ["/" + rel for rel in scan["directories"]],
            "total_size": scan["total_size"],
        }
        write_json_file(origin_manifest_path, origin_document)
        result["notes"].append(
            f"staged kit bytes={scan['total_size']} files={len(scan['files'])} directories={len(scan['directories'])}"
        )
        archive = create_kit_archive(scan, args.workdir)
        result["upload"] = {
            "zip_size": archive["zip_size"],
            "zip_sha256": archive["zip_sha256"],
            "gzip_size": archive["gzip_size"],
        }
        overlay_info = create_overlay(args.image, overlay)
        result["image_info"] = {
            "format": qemu_img_info(args.image).get("format"),
            "virtual_size": qemu_img_info(args.image).get("virtual-size"),
            "overlay_virtual_size": overlay_info.get("virtual-size"),
            "backing_chain": [
                {
                    "filename": row.get("filename"),
                    "format": row.get("format"),
                    "virtual_size": row.get("virtual-size"),
                    "backing_filename": row.get("backing-filename"),
                }
                for row in qemu_img_info(args.image, backing_chain=True)
            ],
        }
        vars_copy.unlink(missing_ok=True)
        shutil.copyfile(OVMF_VARS, vars_copy)
        command = build_qemu_command(
            overlay, vars_copy, serial, monitor, pidfile, args.memory, args.smp
        )
        result["qemu_command"] = command
        result["qemu_command_shell"] = shlex.join(command)
        (args.results / "qemu-command.txt").write_text(shlex.join(command) + "\n", encoding="utf-8")
        try:
            xs = ReverseXshell()
        except OSError as exc:
            raise XshellAdapterError(f"cannot bind reverse xshell listener {XSHELL_HOST}:{XSHELL_PORT}: {exc}") from exc
        qemu_started_monotonic = time.monotonic()
        hard_deadline = qemu_started_monotonic + args.timeout
        stop_reserve = min(10.0, max(3.0, args.timeout / 20.0))
        harvest_reserve = min(90.0, max(15.0, args.timeout / 5.0))
        job_deadline = hard_deadline - harvest_reserve - stop_reserve
        harvest_deadline = hard_deadline - stop_reserve
        result["time_budget"] = {
            "hard_deadline_seconds": args.timeout,
            "job_deadline_offset_seconds": round(job_deadline - qemu_started_monotonic, 3),
            "harvest_deadline_offset_seconds": round(harvest_deadline - qemu_started_monotonic, 3),
            "harvest_reserve_seconds": round(harvest_reserve, 3),
            "stop_reserve_seconds": round(stop_reserve, 3),
        }
        transcript = Transcript(transcript_path, qemu_started_monotonic)
        transcript.event("starting qemu")
        pid = start_guest(command, pidfile, launch_log)
        lock.adopt_qemu(pid)
        result["qemu_pid"] = pid
        transcript.event(f"qemu started pid={pid}")
        monitor_rows = []
        monitor_ok = False
        for attempt in range(1, 11):
            probe = monitor_exchange(monitor, "info status", timeout=3)
            monitor_rows.append({"command": "info status", "attempt": attempt, **probe})
            if "VM status: running" in probe.get("response", ""):
                monitor_ok = True
                break
            time.sleep(0.25)
        probe = monitor_exchange(monitor, "info network", timeout=3)
        monitor_rows.append({"command": "info network", **probe})
        monitor_probe_path.write_text(
            json.dumps({"monitor": str(monitor), "probes": monitor_rows}, indent=2) + "\n",
            encoding="utf-8",
        )
        monitor_ok = any(
            row["command"] == "info status" and "VM status: running" in row.get("response", "")
            for row in monitor_rows
        )
        result["monitor"] = {
            "path": str(monitor),
            "verified": monitor_ok,
            "probes": [
                {
                    "command": row["command"],
                    "ok": row.get("ok", False),
                    "response_tail": row.get("response", "")[-400:],
                    "error": row.get("error", ""),
                }
                for row in monitor_rows
            ],
        }
        if not monitor_ok:
            raise VmUnreachable(f"QEMU monitor did not report a running VM at {monitor}")
        transcript.event("monitor verified")
        banner = xs.accept_until(job_deadline, alive=lambda: process_alive(pid))
        connect_seconds = time.monotonic() - qemu_started_monotonic
        result["connect_seconds"] = round(connect_seconds, 3)
        result["boot_seconds"] = round(connect_seconds, 3)
        result["channel"] = {
            "banner": banner.strip().decode("ascii", errors="replace"),
            "reverse_host": XSHELL_HOST,
            "reverse_port": XSHELL_PORT,
        }
        transcript.event(
            "reverse xshell connected banner=" + banner.strip().decode("ascii", errors="replace")
        )
        upload_begin = time.monotonic()
        chunks = upload_payload_archive(xs, archive, len(scan["files"]), job_deadline, transcript)
        result["upload"]["chunks"] = chunks
        result["upload"]["seconds"] = round(time.monotonic() - upload_begin, 3)
        transcript.event(f"payload uploaded chunks={chunks}")
        launcher_bytes = launcher_text(args.job.name).encode("ascii")
        install_launcher(xs, args.job.name, job_deadline, transcript)
        start_guest_job(xs, job_deadline, transcript)
        job_started = True
        job_started_offset = time.monotonic() - qemu_started_monotonic
        result["channel"]["job_started_seconds"] = round(job_started_offset, 3)
        transcript.event("job start issued")
        power_state = {"pid": pid, "relaunch_budget": 1}

        def alive_or_relaunch():
            nonlocal pid
            if process_alive(power_state["pid"]):
                return True
            if not job_started or power_state["relaunch_budget"] <= 0:
                return False
            power_state["relaunch_budget"] -= 1
            transcript.event(
                "qemu exited after the job started — relaunching the same machine: "
                "a guest hibernation powers off and terminates qemu by design, and the "
                "documented resume is booting the same machine again"
            )
            time.sleep(2.0)
            try:
                power_state["pid"] = start_guest(command, pidfile, launch_log)
            except XshellAdapterError as exc:
                transcript.event(f"relaunch failed: {exc}")
                return False
            lock.adopt_qemu(power_state["pid"])
            result["qemu_pid"] = power_state["pid"]
            # keep the cleanup owner in sync: the finally block stops whatever
            # pid variable names, and a relaunched guest must never leak
            pid = power_state["pid"]
            transcript.event(f"qemu relaunched pid={power_state['pid']}")
            return True

        poll = poll_guest_job(xs, job_deadline, transcript, alive=alive_or_relaunch)
        result["channel"]["job_poll"] = {
            "done": poll["done"],
            "timeout": poll["timeout"],
            "seen_launcher": poll["seen_launcher"],
            "polls": poll["polls"],
            "reconnects": poll.get("reconnects", 0),
        }
        if poll["done"]:
            result["channel"]["job_done_seconds"] = round(
                time.monotonic() - qemu_started_monotonic, 3
            )
            transcript.event("job completion marker observed")
        else:
            result["errors"].append("job did not write DONE.TXT before its execution deadline")
            transcript.event("job execution deadline expired; stopping job before partial harvest")
            try:
                result["channel"]["job_stop"] = stop_guest_job(xs, harvest_deadline, transcript)
            except XshellAdapterError as exc:
                result["errors"].append("job stop before partial harvest failed: " + str(exc))
            transcript.event("partial-result harvest beginning")
        harvest_begin = time.monotonic()
        harvest_document = harvest_workspace(
            xs, scan, harvest_dir, harvest_manifest, harvest_deadline, transcript
        )
        result["channel"]["harvest_seconds"] = round(time.monotonic() - harvest_begin, 3)
        entries = harvest_document.get("entries", [])
        harvest_errors = harvest_document.get("errors", [])
        paths, missing = result_file_state(entries)
        job_exit_code = parse_job_exit_code(harvest_dir)
        status_rows = collect_status_files(harvest_dir)
        completion_problems = []
        if "/results/job.exitcode" in paths and job_exit_code is None:
            completion_problems.append("/RESULTS/job.exitcode unparseable")
        adapter_status = next(
            (
                value
                for key, value in status_rows.items()
                if key.replace("\\", "/").lower() == "results/job.status"
            ),
            None,
        )
        if "/results/job.status" in paths:
            if adapter_status not in ("EXIT_ZERO", "FAILED"):
                completion_problems.append("/RESULTS/job.status invalid")
            elif job_exit_code is not None and (job_exit_code == 0) != (
                adapter_status == "EXIT_ZERO"
            ):
                completion_problems.append("job.exitcode/job.status inconsistent")
        result["missing_completion_files"] = missing
        result["completion_problems"] = completion_problems
        result["harvested_files"] = entries
        result["deleted_workspace_files"] = harvest_document.get("deleted", [])
        result["harvest_errors"] = harvest_errors
        result["job_exit_code"] = job_exit_code
        result["job_status_files"] = status_rows
        if harvest_errors:
            raise IncompleteResults([f"harvest error: {row['path']}" for row in harvest_errors])
        if missing or completion_problems:
            raise IncompleteResults(missing + completion_problems)
        if not poll["done"]:
            return 1, "incomplete"
        return 0, "completed"
    except IncompleteResults as exc:
        result["errors"].append("completion contract incomplete: " + ", ".join(exc.missing))
        return 1, "incomplete"
    except VmUnreachable as exc:
        result["errors"].append(str(exc))
        return 2, "vm_unreachable"
    except XshellTimeout as exc:
        result["errors"].append(str(exc))
        if job_started:
            return 1, "incomplete"
        return 2, "vm_unreachable"
    except XshellChannelError as exc:
        result["errors"].append(str(exc))
        if job_started:
            return 1, "incomplete"
        return 2, "vm_unreachable"
    finally:
        stop_action = None
        if transcript is not None:
            transcript.event("run cleanup beginning")
        if xs is not None:
            xs.close()
        if pid is not None:
            if args.keep_vm and process_alive(pid):
                result["notes"].append(
                    f"--keep-vm: QEMU pid {pid}, overlay {overlay}, monitor {monitor}, and lane lock were left in place"
                )
                keep_lock = True
                result["vm"] = {"keep_vm": True, "stop_action": "kept-running"}
            else:
                stop_action = stop_guest(pid, monitor, graceful=False, pidfile=pidfile)
                result["vm"] = {
                    "keep_vm": False,
                    "stop_action": stop_action,
                    "qemu_still_running": process_alive(pid),
                }
                if process_alive(pid):
                    keep_lock = True
                    result["errors"].append(
                        f"adapter-started QEMU pid {pid} is still running after termination escalation"
                    )
        elif args.keep_vm:
            result["notes"].append("--keep-vm had no effect because QEMU never started")
        if qemu_started_monotonic is not None:
            result.setdefault("vm", {})["wall_seconds"] = round(
                time.monotonic() - qemu_started_monotonic, 3
            )
        if xs is not None:
            result.setdefault("channel", {})["invalid_reverse_connections"] = xs.invalid_connections
        if transcript is not None:
            transcript.close()
        if lane_owned:
            copy_static_evidence(args, args.workdir, launcher_bytes)
        if lane_owned and not args.keep_vm and not keep_lock:
            for path in (
                overlay,
                vars_copy,
                serial,
                pidfile,
                launch_log,
                transcript_path,
                monitor_probe_path,
                origin_manifest_path,
                args.workdir / "xshell-kit.zip",
                args.workdir / "xshell-kit.zip.gz",
            ):
                try:
                    if path.exists() or path.is_symlink():
                        path.unlink()
                except OSError:
                    pass
            try:
                if monitor.exists() or monitor.is_symlink():
                    monitor.unlink()
            except OSError:
                pass
        lock.release(keep=keep_lock)


def main(argv=None):
    args = parse_args(argv)
    try:
        prepare_results_dir(args.results)
    except XshellAdapterError as exc:
        print(f"xshell: {exc}", file=sys.stderr)
        return 2
    result = initial_result(args)
    exit_code = 2
    status = "prerequisite_failed"
    try:
        exit_code, status = run_job(args, result)
    except XshellAdapterError as exc:
        result["errors"].append(str(exc))
        detail = str(exc).lower()
        if any(
            marker in detail
            for marker in (
                "qemu",
                "monitor",
                "reverse xshell listener",
                "lane lock",
                "lane is unavailable",
                "guest reverse",
            )
        ):
            status = "vm_unreachable"
        else:
            status = "prerequisite_failed"
        exit_code = 2
    except Exception as exc:  # noqa: BLE001 - result.json must survive adapter bugs
        result["errors"].append(f"adapter internal error: {exc!r}")
        status = "adapter_error"
        exit_code = 2
    finally:
        copy_static_evidence(args, args.workdir, b"", include_workdir=bool(result.get("scratch_owned")))
        harvest_dir = args.results / "harvested"
        evidence = {
            "result_json": "result.json",
            "qemu_command": "qemu-command.txt",
            "job_copy": args.job.name,
            "launcher_copy": "xshell-launcher.cmd",
            "kit_origin_manifest": "kit-origin-manifest.json",
            "harvest_manifest": "harvest-manifest.json",
            "harvested": "harvested/",
            "serial_log": "serial.log",
            "console_log": "xshell-console.log",
            "monitor_probe": "monitor-probe.txt",
            "qemu_launch_log": "qemu-launch.log",
        }
        result["evidence_paths"] = {
            key: value
            for key, value in evidence.items()
            if (args.results / value.rstrip("/")).exists() or key == "result_json"
        }
        result["sha256"] = file_sha256_map(args.results, harvest_dir)
        result["serial_tail_summary"] = summarize_log(args.results / "serial.log")
        result["console_tail_summary"] = summarize_log(args.results / "xshell-console.log")
        result["status"] = status
        result["exit_code"] = exit_code
        try:
            write_result(args.results, result)
        except OSError as exc:
            print(f"xshell: cannot write result.json: {exc}", file=sys.stderr)
    print(f"xshell: status={status} exit={exit_code} results={args.results}")
    return exit_code


if __name__ == "__main__":
    sys.exit(main())
