#!/usr/bin/env python3
# PROJECT:     LiberNT verification kit
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Execute one verification-kit job in a LiberNT QEMU guest
# COPYRIGHT:   Copyright 2026 LiberNT contributors
"""Run a verification-kit CMD job inside a disposable LiberNT QEMU guest.

Wire contract:
  python3 machines/valpipe.py --job FILE.cmd --kit DIR --results DIR \
      --timeout SECS [--image PATH] [--workdir DIR]

The kit directory is copied to the root of a partitioned FAT32 payload image.
The job is also placed at that root. LiberNT applaunch, enabled through the
libernt.applaunch SMBIOS OEM string, finds launcher.cmd on the payload drive at
logon. The generated launcher calls the job, captures stdout and stderr in
RESULTS, writes job.exitcode, job.status and DONE.TXT, then requests shutdown.
After the VM exits or is stopped, files created or modified on the payload are
harvested into <results>/harvested, preserving payload-relative paths.

Exit codes:
  0  the launcher completion contract completed in the guest, independent of
     the job's own exit status or .status verdict files
  1  the guest launcher started but required completion/result files are
     missing or the payload cannot be harvested
  2  a host prerequisite is missing, the VM cannot be started or reached, or
     applaunch never obtains the payload control channel

The results directory must be absent or empty. result.json is written for every
run that gets far enough to allocate that directory. The default firmware is
the OVMF UEFI lane used by the validation pipeline because it is the NT10-like
lane and avoids SeaBIOS x86-emulator noise. Set VALPIPE_FIRMWARE=seabios to use
QEMU's PC/AT BIOS lane instead. Set VALPIPE_LANE_DIR
to override the host lane-lock directory used on LiberNT validation hosts.
"""

import argparse
import datetime
import hashlib
import json
import os
import re
import shlex
import shutil
import signal
import socket
import struct
import subprocess
import sys
import time
import warnings
from pathlib import Path

with warnings.catch_warnings():
    warnings.simplefilter("ignore", UserWarning)
    try:
        from pyfatfs.PyFatFS import PyFatFS

        PYFATFS_ERROR = None
    except Exception as exc:  # noqa: BLE001 - optional host dependency
        PyFatFS = None
        PYFATFS_ERROR = exc

PART_OFFSET = 1024 * 1024
START_LBA = 2048
DEFAULT_IMAGE = Path(
    "/home/xor/reactos/work/lnt-master-store/os-master-adaaef50347.qcow2"
)
DEFAULT_WORKDIR = Path("/home/xor/reactos/work/valpipe-work")
DEFAULT_LANE_DIR = Path("/home/xor/reactos/work")
PAYLOAD_MIN_SIZE = 96 * 1024 * 1024
PAYLOAD_MAX_SIZE = 2 * 1024 * 1024 * 1024
REQUIRED_RESULT_FILES = (
    "/RESULTS/DONE.TXT",
    "/RESULTS/job.exitcode",
    "/RESULTS/job.stdout.txt",
    "/RESULTS/job.stderr.txt",
    "/RESULTS/job.status",
    "/RESULTS/launcher.log",
)
JOB_NAME_RE = re.compile(r"[A-Za-z0-9_][A-Za-z0-9_.-]{0,63}\.cmd\Z", re.IGNORECASE)
FAT_FORBIDDEN = set('<>:"\\|?*')
FAT_RESERVED = {
    "CON",
    "PRN",
    "AUX",
    "NUL",
    *(f"COM{i}" for i in range(1, 10)),
    *(f"LPT{i}" for i in range(1, 10)),
}
ANSI_RE = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]")
GUEST_TIME_RE = re.compile(r"^\[\s*([0-9]+(?:\.[0-9]+)?)\]")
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


class ValpipeError(Exception):
    """Input, prerequisite or execution error with a user-readable message."""


class LaneLock:
    def __init__(self, lane_dir):
        self.path = lane_dir / "lnt-guest-lane.lock"
        self.token = (
            "tag=valpipe\n"
            f"pid={os.getpid()}\n"
            f"started={datetime.datetime.now(datetime.timezone.utc).isoformat()}\n"
        )
        self.acquired = False

    def acquire(self):
        try:
            with self.path.open("x", encoding="ascii") as handle:
                handle.write(self.token)
            self.acquired = True
        except FileExistsError as exc:
            raise ValpipeError(f"LiberNT guest lane lock is held: {self.path}") from exc
        except OSError as exc:
            raise ValpipeError(f"cannot create lane lock {self.path}: {exc}") from exc

    def release(self):
        if not self.acquired:
            return
        try:
            if self.path.read_text(encoding="ascii", errors="replace") == self.token:
                self.path.unlink()
        except FileNotFoundError:
            pass
        except OSError:
            pass
        self.acquired = False


class SerialWatch:
    def __init__(self, start):
        self.start = start
        self.offset = 0
        self.partial = ""
        self.line_count = 0
        self.boot_loader_seconds = None
        self.boot_loader_guest_seconds = None
        self.applaunch_begin_seconds = None
        self.applaunch_begin_guest_seconds = None
        self.applaunch_begin_drive = None
        self.applaunch_exit_seconds = None
        self.applaunch_exit_code = None
        self.applaunch_done_seconds = None
        self.applaunch_no_disk_seconds = None
        self.poweroff_seen = False
        self.fatal_counts = {name: 0 for name in FATAL_PATTERNS}
        self.warning_count = 0

    def poll(self, serial_path):
        try:
            size = serial_path.stat().st_size
        except OSError:
            return
        if size < self.offset:
            self.offset = 0
            self.partial = ""
        if size == self.offset:
            return
        try:
            with serial_path.open("rb") as handle:
                handle.seek(self.offset)
                data = handle.read(size - self.offset)
        except OSError:
            return
        self.offset += len(data)
        text = self.partial + data.decode("utf-8", errors="replace")
        lines = text.splitlines(keepends=True)
        if lines and not lines[-1].endswith(("\n", "\r")):
            self.partial = lines.pop()
        else:
            self.partial = ""
        for raw in lines:
            self.line_count += 1
            self.observe(raw.rstrip("\r\n"))

    def finish(self, serial_path):
        self.poll(serial_path)
        if self.partial:
            self.line_count += 1
            self.observe(self.partial)
            self.partial = ""

    def observe(self, line):
        clean = ANSI_RE.sub("", line)
        guest_seconds = None
        match = GUEST_TIME_RE.match(clean)
        if match:
            guest_seconds = float(match.group(1))
        elapsed = time.monotonic() - self.start
        if self.boot_loader_seconds is None and "LiberNT OS Loader" in clean:
            self.boot_loader_seconds = elapsed
            self.boot_loader_guest_seconds = guest_seconds
        if "APPLAUNCH_BEGIN" in clean and self.applaunch_begin_seconds is None:
            self.applaunch_begin_seconds = elapsed
            self.applaunch_begin_guest_seconds = guest_seconds
            parts = clean.split("APPLAUNCH_BEGIN", 1)[1].strip().split()
            if parts:
                self.applaunch_begin_drive = parts[0]
        if "APPLAUNCH_EXIT" in clean and self.applaunch_exit_seconds is None:
            self.applaunch_exit_seconds = elapsed
            parts = clean.split("APPLAUNCH_EXIT", 1)[1].strip().split()
            if parts:
                try:
                    self.applaunch_exit_code = int(parts[0], 10)
                except ValueError:
                    self.applaunch_exit_code = None
        if "APPLAUNCH_DONE" in clean and self.applaunch_done_seconds is None:
            self.applaunch_done_seconds = elapsed
        if "APPLAUNCH_NO_DISK" in clean and self.applaunch_no_disk_seconds is None:
            self.applaunch_no_disk_seconds = elapsed
        if "Entering sleep state S5" in clean or "Shutdown: flushing the volumes" in clean:
            self.poweroff_seen = True
        for name, pattern in FATAL_PATTERNS.items():
            if pattern.search(clean):
                self.fatal_counts[name] += 1
        if WARNING_RE.search(clean):
            self.warning_count += 1

    def as_dict(self):
        return {
            "boot_loader_seconds": round_optional(self.boot_loader_seconds),
            "boot_loader_guest_seconds": self.boot_loader_guest_seconds,
            "applaunch_begin_seconds": round_optional(self.applaunch_begin_seconds),
            "applaunch_begin_guest_seconds": self.applaunch_begin_guest_seconds,
            "applaunch_begin_drive": self.applaunch_begin_drive,
            "applaunch_exit_seconds": round_optional(self.applaunch_exit_seconds),
            "applaunch_exit_code": self.applaunch_exit_code,
            "applaunch_done_seconds": round_optional(self.applaunch_done_seconds),
            "applaunch_no_disk_seconds": round_optional(self.applaunch_no_disk_seconds),
            "poweroff_evidence_seen": self.poweroff_seen,
            "fatal_counts": dict(self.fatal_counts),
            "warning_or_error_lines": self.warning_count,
        }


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


def run_checked(command, what):
    try:
        proc = subprocess.run(command, capture_output=True, text=True, check=False)
    except OSError as exc:
        raise ValpipeError(f"cannot run {what}: {exc}") from exc
    if proc.returncode:
        detail = (proc.stderr or proc.stdout or "").strip()
        raise ValpipeError(f"{what} failed ({proc.returncode}): {detail}")
    return proc


def qemu_img_info(image):
    proc = run_checked(
        ["qemu-img", "info", "--output=json", str(image)], f"qemu-img info {image}"
    )
    try:
        return json.loads(proc.stdout)
    except json.JSONDecodeError as exc:
        raise ValpipeError(f"qemu-img info returned non-JSON for {image}") from exc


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


def lock_live(lock_path):
    try:
        text = lock_path.read_text(encoding="ascii", errors="replace")
    except OSError:
        return False, "unreadable"
    match = re.search(r"^pid=([0-9]+)$", text, re.MULTILINE)
    if match:
        pid = int(match.group(1))
        return process_alive(pid), f"pid={pid}"
    return False, "legacy/no-numeric-pid"


def write_mbr(image, size_bytes):
    total_sectors = size_bytes // 512
    count = total_sectors - START_LBA
    if count <= 0 or count > 0xFFFFFFFF:
        raise ValpipeError("payload image size cannot be represented in its MBR")
    mbr = bytearray(512)
    mbr[446:462] = (
        bytes([0x00, 0x20, 0x21, 0x00, 0x0C, 0x51, 0x01, 0x10])
        + START_LBA.to_bytes(4, "little")
        + count.to_bytes(4, "little")
    )
    mbr[510:512] = b"\x55\xaa"
    with image.open("r+b") as handle:
        handle.seek(0)
        handle.write(mbr)


def validate_fat_name(relative):
    for component in relative.parts:
        if not component or component in (".", ".."):
            raise ValpipeError(f"unsafe FAT path component in {relative}")
        if any(ord(ch) < 32 or ch in FAT_FORBIDDEN for ch in component):
            raise ValpipeError(f"kit file name is not valid on FAT/Windows: {relative}")
        if component.endswith((" ", ".")):
            raise ValpipeError(f"kit file name ends in a space or period on Windows: {relative}")
        stem = component.split(".", 1)[0].upper()
        if stem in FAT_RESERVED:
            raise ValpipeError(f"kit file name is reserved on Windows: {relative}")


def copy_kit_to_stage(job, kit, stage):
    if stage.is_symlink() or stage.exists():
        if stage.is_symlink() or stage.is_file():
            stage.unlink()
        else:
            shutil.rmtree(stage)
    stage.mkdir(parents=True)
    for entry in kit.rglob("*"):
        if entry.is_symlink():
            raise ValpipeError(f"kit symlinks are not copied into guest payloads: {entry}")
    for item in sorted(kit.iterdir(), key=lambda p: p.name.lower()):
        if item.name.lower() in ("launcher.cmd", "results"):
            raise ValpipeError(
                f"kit root must not contain {item.name}: the adapter owns that wire file"
            )
        destination = stage / item.name
        if item.is_symlink():
            raise ValpipeError(f"kit symlinks are not copied into guest payloads: {item}")
        if item.is_dir():
            shutil.copytree(item, destination, symlinks=False)
        elif item.is_file():
            shutil.copy2(item, destination)
        else:
            raise ValpipeError(f"unsupported kit entry type: {item}")
    destination = stage / job.name
    try:
        same = destination.exists() and destination.samefile(job)
    except OSError:
        same = False
    if destination.exists() and not same:
        if sha256_file(destination) != sha256_file(job):
            raise ValpipeError(
                f"kit already contains a different root file named {job.name}"
            )
    elif not same:
        shutil.copy2(job, destination)
    seen = {}
    total = 0
    files = 0
    for root, dirs, names in os.walk(stage):
        dirs.sort()
        names.sort()
        for name in dirs + names:
            path = Path(root) / name
            relative = path.relative_to(stage)
            validate_fat_name(relative)
            key = relative.as_posix().lower()
            if key in seen:
                raise ValpipeError(
                    f"case-insensitive FAT name collision: {seen[key]} and {relative.as_posix()}"
                )
            seen[key] = relative.as_posix()
            if path.is_file():
                size = path.stat().st_size
                if size >= 0xFFFFFFFF:
                    raise ValpipeError(f"kit file is too large for FAT32: {path}")
                total += size
                files += 1
    if sha256_file(destination) != sha256_file(job):
        raise ValpipeError("job copy verification failed while staging the payload")
    return total, files


def launcher_text(job_name):
    lines = [
        "@echo off",
        "setlocal EnableExtensions DisableDelayedExpansion",
        'set "ROOT=%~dp0"',
        'set "RES=%ROOT%RESULTS"',
        'mkdir "%RES%" 2>nul',
        '(echo VALPIPE_LAUNCHER_BEGIN %DATE% %TIME%)>"%RES%\\launcher.log"',
        f'(echo VALPIPE_JOB {job_name})>>"%RES%\\launcher.log"',
        'ver >"%RES%\\ver.txt" 2>&1',
        '(echo VALPIPE_JOB_BEGIN %DATE% %TIME%)>>"%RES%\\launcher.log"',
        f'call "%ROOT%{job_name}" >"%RES%\\job.stdout.txt" 2>"%RES%\\job.stderr.txt"',
        'set "RC=%ERRORLEVEL%"',
        '(echo VALPIPE_JOB_RC=%RC%)>>"%RES%\\launcher.log"',
        '(echo %RC%)>"%RES%\\job.exitcode"',
        'if "%RC%"=="0" goto status_zero',
        'echo FAILED>"%RES%\\job.status"',
        "goto status_done",
        ":status_zero",
        'echo EXIT_ZERO>"%RES%\\job.status"',
        ":status_done",
        '(echo VALPIPE_DONE %DATE% %TIME%)>>"%RES%\\launcher.log"',
        'echo DONE>"%RES%\\DONE.TXT"',
        'shutdown /s /t 2 /f >"%RES%\\shutdown.log" 2>&1',
        "exit /b %RC%",
    ]
    return "\r\n".join(lines) + "\r\n"


def fat_join(parent, name):
    return "/" + name if parent == "/" else parent.rstrip("/") + "/" + name


def copy_stage_to_fat(fs, stage):
    manifest = {}
    for root, dirs, files in os.walk(stage):
        dirs.sort()
        files.sort()
        rel_root = Path(root).relative_to(stage)
        remote_root = "/" if rel_root.as_posix() == "." else "/" + rel_root.as_posix()
        if remote_root != "/":
            fs.makedirs(remote_root, recreate=True)
        for dirname in dirs:
            fs.makedirs(fat_join(remote_root, dirname), recreate=True)
        for name in files:
            local = Path(root) / name
            remote = fat_join(remote_root, name)
            digest = hashlib.sha256()
            with local.open("rb") as src, fs.open(remote, "wb") as dst:
                while True:
                    data = src.read(1024 * 512)
                    if not data:
                        break
                    digest.update(data)
                    dst.write(data)
            size = local.stat().st_size
            manifest[remote] = {"size": size, "sha256": digest.hexdigest()}
    return manifest


MULTIFS_FILESYSTEMS = ("ntfs", "ext4", "exfat", "btrfs")


def find_mkfs_exfat():
    """Locate mkfs.exfat, provisioning it from the distro package when absent.

    exfatprogs is not part of minimal host installs, unlike the other mkfs
    tools. Host formatting tools are unpinned system inputs in this pipeline
    by design (mkfs.vfat, mkntfs, mkfs.btrfs all come from the host), so the
    distro's own package fetched with apt download and extracted without root
    is consistent provisioning; the formatted output, not the tool build, is
    the test input. Raises ValpipeError when the host cannot provide it.
    """
    try:
        return find_tool("mkfs.exfat")
    except ValpipeError:
        pass
    cache = DEFAULT_WORKDIR / "host-tools"
    cached = cache / "mkfs.exfat"
    if cached.is_file() and os.access(cached, os.X_OK):
        return str(cached)
    cache.mkdir(parents=True, exist_ok=True)
    import tempfile as _tempfile
    with _tempfile.TemporaryDirectory() as tmp:
        tmp_path = Path(tmp)
        proc = subprocess.run(
            ["apt", "download", "exfatprogs"], cwd=tmp, capture_output=True, text=True, check=False
        )
        debs = list(tmp_path.glob("exfatprogs_*.deb"))
        if proc.returncode or not debs:
            raise ValpipeError(
                "mkfs.exfat missing on the host and exfatprogs could not be fetched "
                f"with apt download: {(proc.stderr or proc.stdout).strip()[:160]}"
            )
        extract = tmp_path / "x"
        proc = subprocess.run(
            ["dpkg-deb", "-x", str(debs[0]), str(extract)], capture_output=True, text=True, check=False
        )
        candidates = list(extract.rglob("mkfs.exfat"))
        if proc.returncode or not candidates:
            raise ValpipeError("exfatprogs package carried no mkfs.exfat binary")
        shutil.copy2(candidates[0], cached)
        cached.chmod(0o755)
    return str(cached)


def make_fs_piece(path, size_mb, kind):
    """Format a raw file of size_mb as the given filesystem, quiet and forced."""
    with open(path, "wb") as handle:
        handle.truncate(size_mb << 20)
    if kind == "ntfs":
        cmd = [find_tool("mkntfs"), "-Q", "-F", "-L", "LNTNTFS", str(path)]
    elif kind == "ext4":
        cmd = [find_tool("mkfs.ext4"), "-q", "-F", "-L", "LNTEXT4", str(path)]
    elif kind == "exfat":
        cmd = [find_mkfs_exfat(), "-L", "LNTEXFAT", str(path)]
    elif kind == "btrfs":
        cmd = [find_tool("mkfs.btrfs"), "-f", "-q", "-L", "LNTBTRFS", str(path)]
    else:
        raise ValpipeError(f"unknown multifs filesystem kind: {kind}")
    proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if proc.returncode:
        raise ValpipeError(
            f"{kind} format failed ({proc.returncode}): {(proc.stderr or proc.stdout).strip()[:200]}"
        )


def write_mbr_entry(handle, ptype, start, count):
    """Write one MBR partition entry at the handle's current position."""
    handle.write(bytes([0x00]) + b"\xfe\xff\xff" + bytes([ptype]) + b"\xfe\xff\xff" + struct.pack("<II", start, count))


def write_ebr(image, lba, entries):
    """Write an extended boot record with up to two entries, terminator included."""
    with open(image, "r+b") as handle:
        handle.seek(lba * 512 + 0x1BE)
        for ptype, start_rel, count in entries:
            write_mbr_entry(handle, ptype, start_rel, count)
        handle.write(b"\x00" * (64 - 16 * len(entries)))
        handle.seek(lba * 512 + 0x1FE)
        handle.write(b"\x55\xaa")


def create_multifs_layout(image, fat_start, fat_secs):
    """Lay the test filesystems next to the FAT32 kit partition so one guest
    boot mounts every writable filesystem the tree ships.

    Geometry is measurement-driven, not symmetric: btrfs never mounted as a
    logical volume inside the extended chain while the same superblock content
    mounted fine as a primary, so btrfs holds a primary slot; exFAT is proven
    in the first logical position. Layout, 1 MiB alignment everywhere:
      p1 FAT32 kit carrier (primary) — size adaptive to the kit
      p2 NTFS 64 MiB (primary)
      p3 btrfs 128 MiB (primary; btrfs cannot format below ~109 MiB)
      p4 extended: logical p5 exFAT 64 MiB, logical p6 ext4 64 MiB
    Returns the layout description for the result notes.
    """
    align = 2048
    part_mb = 64
    btrfs_mb = 128

    ntfs_start = fat_start + fat_secs + align
    ntfs_secs = part_mb << 11
    btrfs_start = ntfs_start + ntfs_secs + align
    btrfs_secs = btrfs_mb << 11
    ext_start = btrfs_start + btrfs_secs + align
    exfat_start = ext_start + align
    exfat_secs = part_mb << 11
    ebr2_lba = exfat_start + exfat_secs
    ext4_start = ebr2_lba + align
    ext4_secs = part_mb << 11
    ext_secs = ext4_start + ext4_secs - ext_start
    total_lba = ext_start + ext_secs + align

    with open(image, "w+b") as handle:
        handle.truncate(total_lba * 512)

    import tempfile as _tempfile
    with _tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        pieces = {
            "ntfs": (part_mb, ntfs_start),
            "btrfs": (btrfs_mb, btrfs_start),
            "exfat": (part_mb, exfat_start),
            "ext4": (part_mb, ext4_start),
        }
        for kind, (size_mb, start) in pieces.items():
            piece = tmp / f"{kind}.img"
            make_fs_piece(piece, size_mb, kind)
            with open(piece, "rb") as src, open(image, "r+b") as dst:
                dst.seek(start * 512)
                while True:
                    chunk = src.read(1 << 20)
                    if not chunk:
                        break
                    dst.write(chunk)

    with open(image, "r+b") as handle:
        handle.seek(0x1BE)
        write_mbr_entry(handle, 0x0C, fat_start, fat_secs)
        write_mbr_entry(handle, 0x07, ntfs_start, ntfs_secs)
        write_mbr_entry(handle, 0x83, btrfs_start, btrfs_secs)
        write_mbr_entry(handle, 0x05, ext_start, ext_secs)
        handle.write(b"\x55\xaa")
    write_ebr(image, ext_start, [
        (0x07, align, exfat_secs),
        (0x05, ebr2_lba - ext_start, ext4_secs + align),
    ])
    write_ebr(image, ebr2_lba, [
        (0x83, align, ext4_secs),
    ])
    return {
        "ntfs_lba": ntfs_start, "btrfs_lba": btrfs_start,
        "exfat_lba": exfat_start, "ext4_lba": ext4_start,
        "total_mb": (total_lba * 512) >> 20,
    }


def create_payload(stage, image, manifest_path):
    total = 0
    files = 0
    for path in stage.rglob("*"):
        if path.is_file():
            total += path.stat().st_size
            files += 1
    estimated = int((total + files * 4096 + 8 * 1024 * 1024) * 1.20)
    size = max(PAYLOAD_MIN_SIZE, estimated)
    size = (size + 1024 * 1024 - 1) // (1024 * 1024) * (1024 * 1024)
    if size > PAYLOAD_MAX_SIZE:
        raise ValpipeError(
            f"kit needs a payload larger than {PAYLOAD_MAX_SIZE // (1024 * 1024)} MiB"
        )
    multifs = os.environ.get("VALPIPE_MULTIFS") == "1"
    image.unlink(missing_ok=True)
    if multifs:
        # the fs lane opts in through VALPIPE_MULTIFS: the payload keeps the
        # kit FAT32 in partition 1 at the standard offset and gains the test
        # filesystem volumes. The FAT is formatted as a piece file sized to
        # the kit and then written into the image: formatting in place would
        # size the filesystem to the whole image remainder and its tables
        # would claim the neighboring partitions.
        fat_mb = max(64, (estimated + (1 << 20) - 1) // (1 << 20) + 8)
        fat_mb = (fat_mb + 15) // 16 * 16
        fat_secs = fat_mb << 11
        layout = create_multifs_layout(image, START_LBA, fat_secs)
        import tempfile as _tempfile
        with _tempfile.TemporaryDirectory() as tmp:
            fat_piece = Path(tmp) / "fat.img"
            with open(fat_piece, "wb") as handle:
                handle.truncate(fat_mb << 20)
            command = [
                find_tool("mkfs.vfat"), "-F", "32", "-n", "LNTKIT", str(fat_piece),
            ]
            proc = subprocess.run(command, capture_output=True, text=True, check=False)
            if proc.returncode:
                raise ValpipeError(
                    "mkfs.vfat piece failed "
                    f"({proc.returncode}): {(proc.stderr or proc.stdout).strip()}"
                )
            with open(fat_piece, "rb") as src, open(image, "r+b") as dst:
                dst.seek(PART_OFFSET)
                while True:
                    chunk = src.read(1 << 20)
                    if not chunk:
                        break
                    dst.write(chunk)
            # a standalone-formatted piece carries hidden-sectors=0, but the
            # volume sits at START_LBA — the boot sector field must say so,
            # exactly what mkfs.vfat --offset produces in the in-place flow
            with open(image, "r+b") as dst:
                dst.seek(PART_OFFSET + 0x1C)
                dst.write(struct.pack("<I", START_LBA))
    else:
        layout = None
        with image.open("wb") as handle:
            handle.truncate(size)
        write_mbr(image, size)
        label = "LNTKIT"
        command = [
            find_tool("mkfs.vfat"),
            "--offset",
            str(START_LBA),
            "-F",
            "32",
            "-n",
            label,
            str(image),
        ]
        proc = subprocess.run(command, capture_output=True, text=True, check=False)
        if proc.returncode:
            raise ValpipeError(
                "mkfs.vfat failed "
                f"({proc.returncode}): {(proc.stderr or proc.stdout).strip()}"
            )
    if PyFatFS is None:
        raise ValpipeError(f"python3-pyfatfs is unavailable: {PYFATFS_ERROR}")
    try:
        with PyFatFS(str(image), offset=PART_OFFSET) as fs:
            manifest = copy_stage_to_fat(fs, stage)
            fs.makedirs("/RESULTS", recreate=True)
    except Exception as exc:
        raise ValpipeError(f"cannot populate FAT payload: {exc}") from exc
    try:
        fd = os.open(image, os.O_RDONLY)
        try:
            os.fsync(fd)
        finally:
            os.close(fd)
    except OSError:
        pass
    manifest_document = {
        "format": 1,
        "partition_offset": PART_OFFSET,
        "partition_lba": START_LBA,
        "image_size": layout["total_mb"] << 20 if multifs else size,
        "multifs": layout if multifs else None,
        "files": manifest,
    }
    manifest_path.write_text(json.dumps(manifest_document, indent=2) + "\n")
    return manifest_document


def create_overlay(base_image, overlay):
    overlay.unlink(missing_ok=True)
    info = qemu_img_info(base_image)
    image_format = info.get("format")
    if image_format not in ("qcow2", "raw"):
        raise ValpipeError(f"unsupported base image format {image_format!r}: {base_image}")
    command = [
        "qemu-img",
        "create",
        "-q",
        "-f",
        "qcow2",
        "-F",
        image_format,
        "-b",
        str(base_image),
        str(overlay),
    ]
    run_checked(command, "qemu-img create overlay")
    overlay_info = qemu_img_info(overlay)
    backing = overlay_info.get("backing-filename")
    if not backing:
        raise ValpipeError("created overlay has no backing file")
    if Path(backing).resolve() != base_image.resolve():
        raise ValpipeError(
            f"created overlay backing mismatch: {backing!r}, expected {str(base_image)!r}"
        )
    return overlay_info


def find_tool(name):
    path = shutil.which(name)
    if path:
        return path
    for directory in ("/usr/sbin", "/sbin", "/usr/local/sbin"):
        candidate = Path(directory) / name
        if candidate.is_file() and os.access(candidate, os.X_OK):
            return str(candidate)
    raise ValpipeError(f"required host tool missing: {name}")


def validate_prerequisites(args):
    for tool in ("qemu-system-x86_64", "qemu-img", "mkfs.vfat"):
        find_tool(tool)
    if PyFatFS is None:
        raise ValpipeError(f"python3-pyfatfs is unavailable: {PYFATFS_ERROR}")
    if not JOB_NAME_RE.fullmatch(args.job.name):
        raise ValpipeError(
            "job file name must be a simple ASCII .cmd name usable in a batch command"
        )
    if args.job.name.lower() == "launcher.cmd":
        raise ValpipeError("launcher.cmd is reserved for the adapter payload launcher")
    if not args.job.is_file():
        raise ValpipeError(f"job file missing: {args.job}")
    if not args.kit.is_dir():
        raise ValpipeError(f"kit directory missing: {args.kit}")
    if not args.image.is_file():
        raise ValpipeError(
            f"LiberNT image missing: {args.image}; pass --image or restore the CI master"
        )
    if args.timeout < 10:
        raise ValpipeError("--timeout must be at least 10 seconds")
    if "," in str(args.workdir) or "," in str(args.results):
        raise ValpipeError("workdir/results paths containing commas are unsupported by QEMU")
    available = memory_available_mb()
    if available < 2400:
        raise ValpipeError(
            f"only {available} MiB memory available; refusing to start a 2048 MiB VM"
        )
    running = qemu_processes()
    if running:
        detail = ", ".join(f"{pid}:{comm}" for pid, comm in running[:4])
        raise ValpipeError(f"another QEMU VM is running; refusing parallel use ({detail})")
    lane_dir = Path(os.environ.get("VALPIPE_LANE_DIR", str(DEFAULT_LANE_DIR)))
    notes = []
    if lane_dir.is_dir():
        for name in ("win11-lane.lock", "lnt-guest-lane.lock"):
            path = lane_dir / name
            if path.exists():
                live, detail = lock_live(path)
                if live:
                    raise ValpipeError(f"host VM lane lock is live: {path} ({detail})")
                notes.append(f"{name} present but no live numeric owner ({detail})")
    return lane_dir if lane_dir.is_dir() else None, notes


def prepare_results_dir(path):
    if path.exists() and not path.is_dir():
        raise ValpipeError(f"results path exists and is not a directory: {path}")
    path.mkdir(parents=True, exist_ok=True)
    try:
        next(path.iterdir())
    except StopIteration:
        return
    raise ValpipeError(f"results directory must be empty or absent: {path}")


def firmware_args(workdir, firmware):
    if firmware == "seabios":
        return [], None
    if firmware != "ovmf":
        raise ValpipeError("VALPIPE_FIRMWARE must be seabios or ovmf")
    code = Path("/usr/share/OVMF/OVMF_CODE_4M.fd")
    template = Path("/usr/share/OVMF/OVMF_VARS_4M.fd")
    if not code.is_file() or not template.is_file():
        raise ValpipeError("OVMF 4M firmware files are missing under /usr/share/OVMF")
    vars_copy = workdir / "valpipe-OVMF_VARS.fd"
    vars_copy.unlink(missing_ok=True)
    shutil.copyfile(template, vars_copy)
    return [
        "-drive",
        f"if=pflash,format=raw,unit=0,file={code},readonly=on",
        "-drive",
        f"if=pflash,format=raw,unit=1,file={vars_copy}",
    ], vars_copy


def create_blkdebug_scratch(workdir, scratch_path, size_mib):
    """Create a partitioned FAT scratch image carrying a discovery marker.

    The layout mirrors the payload disk (MBR, FAT32 at the same offset) because
    that is the layout LiberNT's USB storage path is proven to enumerate. The
    guest job discovers the disk by scanning drive letters for SCRATCH.MRK
    rather than guessing enumeration order.
    """
    size = size_mib << 20
    if scratch_path.exists() or scratch_path.is_symlink():
        scratch_path.unlink()
    with scratch_path.open("wb") as handle:
        handle.truncate(size)
    write_mbr(scratch_path, size)
    command = [
        find_tool("mkfs.vfat"),
        "--offset",
        str(START_LBA),
        "-F",
        "32",
        "-n",
        "LNTSCRATCH",
        str(scratch_path),
    ]
    proc = subprocess.run(command, capture_output=True, text=True, check=False)
    if proc.returncode:
        raise ValpipeError(
            "mkfs.vfat failed for scratch "
            f"({proc.returncode}): {(proc.stderr or proc.stdout).strip()}"
        )
    if PyFatFS is None:
        raise ValpipeError(f"python3-pyfatfs is unavailable: {PYFATFS_ERROR}")
    try:
        with PyFatFS(str(scratch_path), offset=PART_OFFSET) as fatfs:
            if fatfs.exists("SCRATCH.MRK"):
                fatfs.remove("SCRATCH.MRK")
            fatfs.writebytes("SCRATCH.MRK", b"blkdebug-scratch\n")
    except Exception as exc:
        raise ValpipeError(f"cannot seed scratch marker: {exc}") from exc
    return scratch_path


def build_qemu_command(overlay, payload, serial, monitor, pidfile, firmware_extra, scratch=None):
    scratch_args = []
    if scratch is not None:
        rules, image = scratch
        scratch_args = [
            "-drive",
            f"file=blkdebug:{rules}:{image},if=none,id=valpipescratch",
            "-device",
            "usb-storage,drive=valpipescratch,removable=on",
        ]
    return [
        "qemu-system-x86_64",
        "-machine",
        "q35,accel=kvm",
        "-cpu",
        "host",
        "-smp",
        "2",
        "-m",
        "2048",
        "-smbios",
        "type=11,value=libernt.applaunch",
        *firmware_extra,
        "-device",
        "qemu-xhci,id=xhci",
        "-device",
        "usb-tablet",
        "-drive",
        f"file={overlay},if=ide,format=qcow2,media=disk",
        "-drive",
        f"file={payload},if=none,id=valpipepay,format=raw,media=disk",
        "-device",
        "usb-storage,drive=valpipepay,removable=on",
        *scratch_args,
        "-netdev",
        "user,id=n0",
        "-device",
        "e1000,netdev=n0",
        "-display",
        "none",
        "-no-reboot",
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
        time.sleep(0.2)
    return not process_alive(pid)


def monitor_command(monitor, command):
    try:
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sock:
            sock.settimeout(2)
            sock.connect(str(monitor))
            try:
                sock.recv(4096)
            except (TimeoutError, OSError):
                pass
            sock.sendall(command.encode("ascii") + b"\n")
            end = time.monotonic() + 1.5
            while time.monotonic() < end:
                try:
                    data = sock.recv(4096)
                    if not data:
                        break
                except (TimeoutError, OSError):
                    break
            return True
    except OSError:
        return False


def stop_guest(pid, monitor, graceful, pidfile):
    if not process_alive(pid):
        return "already-exited"
    if not qemu_pid_matches(pid, pidfile):
        return "owner-mismatch-no-signal"
    actions = []
    if graceful and monitor_command(monitor, "system_powerdown"):
        actions.append("system_powerdown")
        if wait_pid_exit(pid, 5):
            return "+".join(actions) + ":exited"
    if monitor_command(monitor, "quit"):
        actions.append("monitor_quit")
        if wait_pid_exit(pid, 3):
            return "+".join(actions) + ":exited"
    if not qemu_pid_matches(pid, pidfile):
        return "+".join(actions) + ":owner-lost-no-signal"
    try:
        os.kill(pid, signal.SIGTERM)
        actions.append("sigterm")
    except OSError:
        pass
    if wait_pid_exit(pid, 1.5):
        return "+".join(actions) + ":exited"
    if not qemu_pid_matches(pid, pidfile):
        return "+".join(actions) + ":owner-lost-no-signal"
    try:
        os.kill(pid, signal.SIGKILL)
        actions.append("sigkill")
    except OSError:
        pass
    wait_pid_exit(pid, 1.0)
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
            raise ValpipeError(f"QEMU did not start: {exc}") from exc
    if proc.returncode:
        try:
            detail = launch_log.read_text(errors="replace").strip()
        except OSError:
            detail = ""
        raise ValpipeError(f"QEMU did not start ({proc.returncode}): {detail}")
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        try:
            pid = int(pidfile.read_text().strip())
            if qemu_pid_matches(pid, pidfile):
                break
        except (OSError, ValueError):
            time.sleep(0.1)
    else:
        raise ValpipeError("QEMU started but its pidfile/process ownership is missing")
    try:
        Path(f"/proc/{pid}/oom_score_adj").write_text("1000\n")
    except OSError:
        pass
    return pid


def wait_for_guest(pid, serial, monitor, pidfile, timeout):
    start = time.monotonic()
    deadline = start + timeout
    boot_grace = min(timeout, min(120, max(30, timeout // 2)))
    boot_deadline = start + boot_grace
    watcher = SerialWatch(start)
    completion_since = None
    stop_action = None
    reason = "running"
    while True:
        watcher.poll(serial)
        now = time.monotonic()
        if not process_alive(pid):
            reason = "exited"
            break
        if watcher.applaunch_no_disk_seconds is not None:
            reason = "applaunch_no_disk"
            stop_action = stop_guest(pid, monitor, graceful=False, pidfile=pidfile)
            break
        if watcher.applaunch_exit_seconds is not None:
            if completion_since is None:
                completion_since = now
            if now - completion_since >= 10:
                reason = "applaunch_exit_shutdown_wait"
                stop_action = stop_guest(pid, monitor, graceful=True, pidfile=pidfile)
                break
        if watcher.applaunch_begin_seconds is None and now >= boot_deadline:
            reason = "boot_control_timeout"
            stop_action = stop_guest(pid, monitor, graceful=False, pidfile=pidfile)
            break
        if now >= deadline:
            reason = "hard_timeout"
            stop_action = stop_guest(pid, monitor, graceful=True, pidfile=pidfile)
            break
        time.sleep(0.5)
    watcher.finish(serial)
    wait_pid_exit(pid, 0.5)
    return watcher, reason, time.monotonic() - start, stop_action


def iter_fat_files(fs, directory="/"):
    for name in sorted(fs.listdir(directory)):
        if name in (".", ".."):
            continue
        remote = fat_join(directory, name)
        if fs.isdir(remote):
            yield from iter_fat_files(fs, remote)
        elif fs.isfile(remote):
            yield remote


def read_fat_hash(fs, remote):
    digest = hashlib.sha256()
    size = 0
    with fs.open(remote, "rb") as handle:
        while True:
            data = handle.read(1024 * 512)
            if not data:
                break
            size += len(data)
            digest.update(data)
    return size, digest.hexdigest()


def copy_fat_file(fs, remote, local):
    local.parent.mkdir(parents=True, exist_ok=True)
    digest = hashlib.sha256()
    size = 0
    with fs.open(remote, "rb") as src, local.open("wb") as dst:
        while True:
            data = src.read(1024 * 512)
            if not data:
                break
            size += len(data)
            digest.update(data)
            dst.write(data)
    return size, digest.hexdigest()


def harvest_payload(payload, original_manifest, harvest_dir, manifest_output):
    if PyFatFS is None:
        raise ValpipeError(f"python3-pyfatfs is unavailable: {PYFATFS_ERROR}")
    original = original_manifest.get("files", {})
    entries = []
    seen = set()
    errors = []
    harvest_dir.mkdir(parents=True, exist_ok=True)
    try:
        with PyFatFS(str(payload), offset=PART_OFFSET, read_only=True) as fs:
            try:
                remotes = list(iter_fat_files(fs))
            except Exception as exc:
                raise ValpipeError(f"cannot enumerate payload FAT: {exc}") from exc
            for remote in remotes:
                seen.add(remote)
                try:
                    before = original.get(remote)
                    size = fs.getsize(remote)
                    unchanged_size = before is not None and int(before.get("size", -1)) == size
                    local = harvest_dir / remote.lstrip("/")
                    if unchanged_size:
                        check_size, check_hash = read_fat_hash(fs, remote)
                        if check_hash == before.get("sha256") and check_size == size:
                            continue
                        copy_size, copy_hash = check_size, check_hash
                        local.parent.mkdir(parents=True, exist_ok=True)
                        with fs.open(remote, "rb") as src, local.open("wb") as dst:
                            shutil.copyfileobj(src, dst, 1024 * 512)
                    else:
                        copy_size, copy_hash = copy_fat_file(fs, remote, local)
                    entries.append(
                        {
                            "path": remote,
                            "state": "new" if before is None else "modified",
                            "size": copy_size,
                            "sha256": copy_hash,
                        }
                    )
                except Exception as exc:  # noqa: BLE001 - harvest every readable file before reporting
                    errors.append({"path": remote, "error": repr(exc)})
    except ValpipeError:
        raise
    except Exception as exc:
        raise ValpipeError(f"cannot open harvested payload FAT: {exc}") from exc
    deleted = sorted(path for path in original if path not in seen)
    document = {
        "format": 1,
        "entries": entries,
        "deleted": deleted,
        "errors": errors,
    }
    document["read_errors"] = errors
    manifest_output.write_text(json.dumps(document, indent=2) + "\n")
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


def summarize_serial(serial_path):
    empty = {
        "line_count": 0,
        "tail_lines": [],
        "fatal_counts": {name: 0 for name in FATAL_PATTERNS},
        "warning_or_error_lines": 0,
    }
    try:
        text = serial_path.read_bytes().decode("utf-8", errors="replace")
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
    serial = results_dir / "serial.log"
    if serial.is_file():
        mapping["serial.log"] = sha256_file(serial)
    return dict(sorted(mapping.items()))


def write_result(results_dir, result):
    result["schema_version"] = 1
    result["written_utc"] = datetime.datetime.now(datetime.timezone.utc).isoformat()
    temporary = results_dir / ".result.json.tmp"
    target = results_dir / "result.json"
    temporary.write_text(json.dumps(result, indent=2, sort_keys=True) + "\n")
    os.replace(temporary, target)


def parse_args(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--job", type=Path, required=True)
    parser.add_argument("--kit", type=Path, required=True)
    parser.add_argument("--results", type=Path, required=True)
    parser.add_argument("--timeout", type=int, required=True)
    parser.add_argument("--image", type=Path, default=DEFAULT_IMAGE)
    parser.add_argument("--workdir", type=Path, default=DEFAULT_WORKDIR)
    parser.add_argument(
        "--blkdebug-rules",
        type=Path,
        default=None,
        help="QEMU blkdebug rules file: attach a scratch disk through the fault-injection filter",
    )
    parser.add_argument(
        "--blkdebug-scratch-mib",
        type=int,
        default=64,
        help="scratch disk size in MiB when --blkdebug-rules is given (default 64)",
    )
    args = parser.parse_args(argv)
    args.job = args.job.expanduser().resolve()
    args.kit = args.kit.expanduser().resolve()
    args.results = args.results.expanduser().resolve()
    args.image = args.image.expanduser().resolve()
    args.workdir = args.workdir.expanduser().resolve()
    if args.blkdebug_rules is None:
        env_rules = os.environ.get("VALPIPE_BLKDEBUG_RULES", "").strip()
        if env_rules:
            args.blkdebug_rules = Path(env_rules)
    if args.blkdebug_rules is not None:
        args.blkdebug_rules = args.blkdebug_rules.expanduser().resolve()
    return args


def initial_result(args):
    return {
        "status": "running",
        "exit_code": None,
        "boot_seconds": None,
        "evidence_paths": {},
        "sha256": {},
        "serial_tail_summary": {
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
        "qemu_command": [],
        "qemu_command_shell": "",
        "job_exit_code": None,
        "job_status_files": {},
        "errors": [],
        "notes": [],
    }


def run_job(args, result):
    lane_dir, lane_notes = validate_prerequisites(args)
    result["notes"].extend(lane_notes)
    args.workdir.mkdir(parents=True, exist_ok=True)
    stage = args.workdir / "payload-stage"
    payload = args.workdir / "valpipe-payload.raw"
    overlay = args.workdir / "valpipe-overlay.qcow2"
    serial = args.workdir / "valpipe-serial.log"
    monitor = args.workdir / "valpipe-monitor.sock"
    pidfile = args.workdir / "valpipe-qemu.pid"
    launch_log = args.workdir / "valpipe-qemu-launch.log"
    origin_manifest_path = args.workdir / "valpipe-origin-manifest.json"
    ovmf_vars = args.workdir / "valpipe-OVMF_VARS.fd"
    harvest_dir = args.results / "harvested"
    harvest_manifest = args.results / "harvest-manifest.json"
    for path in (payload, overlay, serial, monitor, pidfile, launch_log, ovmf_vars):
        if path.exists() or path.is_symlink():
            path.unlink()
    lock = LaneLock(lane_dir) if lane_dir else None
    pid = None
    try:
        if lock:
            lock.acquire()
        total, files = copy_kit_to_stage(args.job, args.kit, stage)
        result["notes"].append(f"staged kit bytes={total} files={files}")
        (stage / "launcher.cmd").write_bytes(launcher_text(args.job.name).encode("ascii"))
        original_manifest = create_payload(stage, payload, origin_manifest_path)
        overlay_info = create_overlay(args.image, overlay)
        result["image_info"] = {
            "format": qemu_img_info(args.image).get("format"),
            "virtual_size": qemu_img_info(args.image).get("virtual-size"),
            "overlay_virtual_size": overlay_info.get("virtual-size"),
        }
        firmware = os.environ.get("VALPIPE_FIRMWARE", "ovmf").strip().lower()
        extra, _ovmf_vars = firmware_args(args.workdir, firmware)
        result["firmware"] = firmware
        scratch = None
        if args.blkdebug_rules is not None:
            if not args.blkdebug_rules.is_file():
                raise ValpipeError(f"blkdebug rules file missing: {args.blkdebug_rules}")
            scratch_image = create_blkdebug_scratch(
                args.workdir, args.workdir / "valpipe-scratch.raw", args.blkdebug_scratch_mib
            )
            scratch = (args.blkdebug_rules, scratch_image)
            result["blkdebug"] = {
                "rules": str(args.blkdebug_rules),
                "scratch_image": str(scratch_image),
                "scratch_mib": args.blkdebug_scratch_mib,
            }
        command = build_qemu_command(
            overlay, payload, serial, monitor, pidfile, extra, scratch=scratch
        )
        result["qemu_command"] = command
        result["qemu_command_shell"] = shlex.join(command)
        (args.results / "qemu-command.txt").write_text(
            shlex.join(command) + "\n", encoding="utf-8"
        )
        pid = start_guest(command, pidfile, launch_log)
        result["qemu_pid"] = pid
        watcher, stop_reason, elapsed, stop_action = wait_for_guest(
            pid, serial, monitor, pidfile, args.timeout
        )
        result["vm"] = watcher.as_dict()
        result["vm"]["stop_reason"] = stop_reason
        result["vm"]["stop_action"] = stop_action
        result["vm"]["wall_seconds"] = round(elapsed, 3)
        result["boot_seconds"] = round_optional(watcher.applaunch_begin_seconds)
        if process_alive(pid):
            raise VmUnreachable("QEMU process is still alive after adapter termination")
        pid = None
        try:
            harvest_document = harvest_payload(
                payload, original_manifest, harvest_dir, harvest_manifest
            )
        except ValpipeError as exc:
            result["errors"].append(f"payload harvest failed: {exc}")
            if watcher.applaunch_begin_seconds is not None:
                return 1, "incomplete"
            raise
        entries = harvest_document.get("entries", [])
        read_errors = harvest_document.get("read_errors") or []
        if read_errors:
            result["harvest_read_errors"] = read_errors
            result["notes"].append(
                "payload harvest read errors on %d file(s); completion contract is unaffected unless listed missing" % len(read_errors)
            )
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
        result["deleted_payload_files"] = harvest_document.get("deleted", [])
        result["job_exit_code"] = job_exit_code
        result["job_status_files"] = status_rows
        if missing or completion_problems:
            if watcher.applaunch_begin_seconds is not None or entries:
                raise IncompleteResults(missing + completion_problems)
            raise VmUnreachable("applaunch did not produce payload results")
        return 0, "completed"
    except IncompleteResults as exc:
        result["errors"].append("completion contract incomplete: " + ", ".join(exc.missing))
        return 1, "incomplete"
    except VmUnreachable as exc:
        result["errors"].append(str(exc))
        return 2, "vm_unreachable"
    finally:
        if pid is not None:
            stop_guest(pid, monitor, graceful=False, pidfile=pidfile)
        copy_static_evidence(args)
        for path in (
            overlay,
            payload,
            serial,
            monitor,
            pidfile,
            launch_log,
            origin_manifest_path,
            ovmf_vars,
        ):
            try:
                if path.exists() or path.is_symlink():
                    path.unlink()
            except OSError:
                pass
        try:
            if stage.exists() or stage.is_symlink():
                if stage.is_symlink() or stage.is_file():
                    stage.unlink()
                else:
                    shutil.rmtree(stage)
        except OSError:
            pass
        if lock:
            lock.release()


class IncompleteResults(Exception):
    def __init__(self, missing):
        super().__init__("required completion files missing")
        self.missing = missing


class VmUnreachable(Exception):
    pass


def copy_static_evidence(args):
    job_target = args.results / args.job.name
    try:
        shutil.copyfile(args.job, job_target)
    except OSError:
        pass
    launcher = args.workdir / "payload-stage" / "launcher.cmd"
    if launcher.is_file():
        try:
            shutil.copyfile(launcher, args.results / "launcher.cmd")
        except OSError:
            pass
    origin = args.workdir / "valpipe-origin-manifest.json"
    if origin.is_file():
        try:
            shutil.copyfile(origin, args.results / "payload-origin-manifest.json")
        except OSError:
            pass
    launch = args.workdir / "valpipe-qemu-launch.log"
    if launch.is_file():
        try:
            shutil.copyfile(launch, args.results / "qemu-launch.log")
        except OSError:
            pass
    serial = args.workdir / "valpipe-serial.log"
    if serial.is_file():
        try:
            shutil.copyfile(serial, args.results / "serial.log")
        except OSError:
            pass


def main(argv=None):
    args = parse_args(argv)
    try:
        prepare_results_dir(args.results)
    except ValpipeError as exc:
        print(f"valpipe: {exc}", file=sys.stderr)
        return 2
    result = initial_result(args)
    exit_code = 2
    status = "prerequisite_failed"
    try:
        exit_code, status = run_job(args, result)
    except ValpipeError as exc:
        result["errors"].append(str(exc))
        if "QEMU" in str(exc) or "applaunch" in str(exc):
            status = "vm_unreachable"
        else:
            status = "prerequisite_failed"
        exit_code = 2
    except Exception as exc:  # noqa: BLE001 - result.json must survive adapter bugs
        result["errors"].append(f"adapter internal error: {exc!r}")
        status = "adapter_error"
        exit_code = 2
    finally:
        copy_static_evidence(args)
        harvest_dir = args.results / "harvested"
        evidence = {
            "result_json": "result.json",
            "qemu_command": "qemu-command.txt",
            "job_copy": args.job.name,
            "launcher_copy": "launcher.cmd",
            "payload_origin_manifest": "payload-origin-manifest.json",
            "harvest_manifest": "harvest-manifest.json",
            "harvested": "harvested/",
            "serial_log": "serial.log",
            "qemu_launch_log": "qemu-launch.log",
        }
        result["evidence_paths"] = {
            key: value
            for key, value in evidence.items()
            if (args.results / value.rstrip("/")).exists() or key == "result_json"
        }
        result["sha256"] = file_sha256_map(args.results, harvest_dir)
        result["serial_tail_summary"] = summarize_serial(args.results / "serial.log")
        result["status"] = status
        result["exit_code"] = exit_code
        try:
            write_result(args.results, result)
        except OSError as exc:
            print(f"valpipe: cannot write result.json: {exc}", file=sys.stderr)
    print(f"valpipe: status={status} exit={exit_code} results={args.results}")
    return exit_code


if __name__ == "__main__":
    sys.exit(main())
