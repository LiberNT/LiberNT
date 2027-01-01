#!/usr/bin/env python3
# PROJECT:     LiberNT verification kit
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Produce a Windows 11 qcow2 overlay with UAC token filtering disabled
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
"""Create a Windows 11 qcow2 overlay with EnableLUA=0 entirely in userland.

Wire contract:
  python3 machines/mknoalu.py --base BASE.qcow2 --output OUT.qcow2 \
      [--workdir DIR] [--keep-temp]

The base image is never opened writable. The tool creates a fresh qcow2 overlay,
locates the largest Microsoft basic-data GPT partition (public type GUID
EBD0A0A2-B9E5-4433-87C0-68B6B72699C7, stored in the GPT byte order), exports
exactly that byte range with qemu-storage-daemon's FUSE exporter, clears the
NTFS dirty flag with ntfsfix, extracts the SOFTWARE hive with ntfscat, patches
the single inline DWORD vk cell for EnableLUA from 1 to 0, writes the hive back
with ntfscp, and then re-extracts it. Success is reported only after the
readback parses cleanly with python-registry, EnableLUA is 0, the neighboring
ConsentPromptBehaviorAdmin and PromptOnSecureDesktop values are unchanged, and
the re-extracted hive has the same size and SHA-256 as the patched hive.

No sudo, root, nbd device, loop device or guest boot is involved. The output
path must not exist; it is reserved atomically before qemu-img runs. An
incomplete output is removed if the pipeline fails. --workdir selects scratch
space for the two hive copies and small control files and defaults to the
output directory; do not choose a small tmpfs for a large hive. --keep-temp
retains that scratch directory for diagnosis.

Exit status is 0 only after the complete readback verification and final
backing-chain sanity check. It is 1 for validation, execution or cleanup
failure, 2 for command-line usage errors, and 130 for interruption.
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import signal
import stat
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

SECTOR_SIZE = 512
FIRST_MIB = 1024 * 1024
BASIC_DATA_PARTITION_GUID = bytes.fromhex("a2a0d0ebe5b9334487c068b6b72699c7")
EMPTY_GUID = b"\0" * 16
POLICY_KEY_PATH = "Microsoft\\Windows\\CurrentVersion\\Policies\\System"
ENABLE_LUA_NAME = b"EnableLUA"
REQUIRED_POLICY_VALUES = (
    "EnableLUA",
    "ConsentPromptBehaviorAdmin",
    "PromptOnSecureDesktop",
)
NEIGHBOR_POLICY_VALUES = ("ConsentPromptBehaviorAdmin", "PromptOnSecureDesktop")
REG_DWORD = 4
INLINE_DWORD_DATA_SIZE = 0x80000004
QEMU_IMG_TIMEOUT = 30
STORAGE_DAEMON_TIMEOUT = 20
EXPORT_READY_TIMEOUT = 10
NTFS_TOOL_TIMEOUT = 300
CLEANUP_TIMEOUT = 15
SOFTWARE_HIVE_PATH = "/Windows/System32/config/SOFTWARE"
REQUIRED_TOOLS = (
    "qemu-img",
    "qemu-storage-daemon",
    "ntfscat",
    "ntfscp",
    "ntfsfix",
    "fusermount",
)


class MkNoaluError(Exception):
    """Input, prerequisite or execution error with a user-readable message."""


def step(message):
    print(f"mknoalu: {message}", flush=True)


def detail_text(text, limit=1200):
    text = (text or "").strip()
    if len(text) > limit:
        return text[:limit] + "...<truncated>"
    return text


def run_checked(command, what, timeout):
    try:
        proc = subprocess.run(
            command,
            capture_output=True,
            text=True,
            errors="replace",
            check=False,
            timeout=timeout,
        )
    except subprocess.TimeoutExpired as exc:
        raise MkNoaluError(f"{what} timed out after {timeout} seconds") from exc
    except OSError as exc:
        raise MkNoaluError(f"cannot run {what}: {exc}") from exc
    if proc.returncode:
        detail = detail_text(proc.stderr or proc.stdout)
        raise MkNoaluError(f"{what} failed ({proc.returncode}): {detail}")
    return proc


def run_merged(command, what, timeout):
    try:
        proc = subprocess.run(
            command,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            errors="replace",
            check=False,
            timeout=timeout,
        )
    except subprocess.TimeoutExpired as exc:
        raise MkNoaluError(f"{what} timed out after {timeout} seconds") from exc
    except OSError as exc:
        raise MkNoaluError(f"cannot run {what}: {exc}") from exc
    if proc.returncode:
        raise MkNoaluError(
            f"{what} failed ({proc.returncode}): {detail_text(proc.stdout)}"
        )
    return proc


def run_to_file(command, output, what, timeout):
    try:
        handle = output.open("wb")
    except OSError as exc:
        raise MkNoaluError(f"cannot create {output}: {exc}") from exc
    with handle:
        try:
            proc = subprocess.run(
                command,
                stdout=handle,
                stderr=subprocess.PIPE,
                check=False,
                timeout=timeout,
            )
        except subprocess.TimeoutExpired as exc:
            raise MkNoaluError(f"{what} timed out after {timeout} seconds") from exc
        except OSError as exc:
            raise MkNoaluError(f"cannot run {what}: {exc}") from exc
    if proc.returncode:
        detail = detail_text(proc.stderr.decode("utf-8", errors="replace"))
        raise MkNoaluError(f"{what} failed ({proc.returncode}): {detail}")
    return proc


def run_cleanup_command(command, timeout):
    try:
        proc = subprocess.run(
            command,
            capture_output=True,
            text=True,
            errors="replace",
            check=False,
            timeout=timeout,
        )
    except subprocess.TimeoutExpired:
        return 124, f"timed out after {timeout} seconds"
    except OSError as exc:
        return 127, str(exc)
    return proc.returncode, detail_text(proc.stderr or proc.stdout)


def qemu_img_info(qemu_img, image):
    proc = run_checked(
        [qemu_img, "info", "--output=json", str(image)],
        f"qemu-img info {image}",
        QEMU_IMG_TIMEOUT,
    )
    try:
        return json.loads(proc.stdout)
    except json.JSONDecodeError as exc:
        raise MkNoaluError(f"qemu-img info returned non-JSON for {image}") from exc


def find_tool(name):
    path = shutil.which(name)
    if path:
        return path
    for directory in ("/usr/sbin", "/sbin", "/usr/local/sbin"):
        candidate = Path(directory) / name
        if candidate.is_file() and os.access(candidate, os.X_OK):
            return str(candidate)
    raise MkNoaluError(f"required host tool missing: {name}")


def process_alive(pid):
    try:
        os.kill(pid, 0)
    except OSError:
        return False
    try:
        stat_data = Path(f"/proc/{pid}/stat").read_bytes()
        state = stat_data.rsplit(b") ", 1)[1][:1]
        return state != b"Z"
    except (OSError, IndexError):
        return True


def sha256_file(path):
    digest = hashlib.sha256()
    try:
        with path.open("rb") as handle:
            for data in iter(lambda: handle.read(1024 * 1024), b""):
                digest.update(data)
    except OSError as exc:
        raise MkNoaluError(f"cannot hash {path}: {exc}") from exc
    return digest.hexdigest()


def qemu_option_escape(value):
    return str(value).replace(",", ",,")


def validate_prerequisites(args):
    tools = {name: find_tool(name) for name in REQUIRED_TOOLS}
    try:
        from Registry import Registry
    except ImportError as exc:
        raise MkNoaluError(
            "python-registry is required (import 'Registry' failed); install python-registry 1.3.1 or newer"
        ) from exc
    if not hasattr(Registry, "Registry"):
        raise MkNoaluError("python-registry is installed but does not provide Registry.Registry")
    if not args.base.is_file():
        raise MkNoaluError(f"base image missing: {args.base}")
    if os.path.lexists(args.output):
        raise MkNoaluError(f"output already exists; refusing to overwrite: {args.output}")
    if not args.output.parent.is_dir():
        raise MkNoaluError(f"output directory missing: {args.output.parent}")
    if args.workdir.exists() and not args.workdir.is_dir():
        raise MkNoaluError(f"workdir exists and is not a directory: {args.workdir}")
    try:
        args.workdir.mkdir(parents=True, exist_ok=True)
    except OSError as exc:
        raise MkNoaluError(f"cannot create workdir {args.workdir}: {exc}") from exc
    base_info = qemu_img_info(tools["qemu-img"], args.base)
    if base_info.get("format") != "qcow2":
        raise MkNoaluError(
            f"base image must be qcow2: {args.base} has format {base_info.get('format')!r}"
        )
    return tools, base_info


def verify_overlay_backing(qemu_img, output, base, base_info=None):
    info = qemu_img_info(qemu_img, output)
    if info.get("format") != "qcow2":
        raise MkNoaluError(
            f"overlay has unexpected format {info.get('format')!r}: {output}"
        )
    backing = info.get("full-backing-filename") or info.get("backing-filename")
    if not backing:
        raise MkNoaluError(f"overlay has no backing file: {output}")
    backing_path = Path(backing)
    if not backing_path.is_absolute():
        backing_path = output.parent / backing_path
    if os.path.realpath(backing_path) != os.path.realpath(base):
        raise MkNoaluError(
            f"overlay backing mismatch: {output} points at {backing_path}, not {base}"
        )
    if info.get("backing-filename-format") != "qcow2":
        raise MkNoaluError(
            f"overlay backing format is {info.get('backing-filename-format')!r}, not qcow2"
        )
    if base_info is not None and info.get("virtual-size") != base_info.get("virtual-size"):
        raise MkNoaluError(
            f"overlay virtual size {info.get('virtual-size')} does not match base virtual size {base_info.get('virtual-size')}"
        )
    return info


def create_output_placeholder(output):
    try:
        fd = os.open(output, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o666)
    except FileExistsError as exc:
        raise MkNoaluError(f"output appeared before creation; refusing to overwrite: {output}") from exc
    except OSError as exc:
        raise MkNoaluError(f"cannot create output placeholder {output}: {exc}") from exc
    try:
        os.close(fd)
    except OSError as exc:
        raise MkNoaluError(f"cannot close output placeholder {output}: {exc}") from exc


def initialize_overlay(qemu_img, base, output, base_info):
    run_checked(
        [
            qemu_img,
            "create",
            "-q",
            "-f",
            "qcow2",
            "-F",
            "qcow2",
            "-b",
            str(base),
            str(output),
        ],
        f"qemu-img create {output}",
        QEMU_IMG_TIMEOUT,
    )
    return verify_overlay_backing(qemu_img, output, base, base_info)


def extract_first_mib(qemu_img, image, destination):
    run_checked(
        [
            qemu_img,
            "dd",
            f"if={image}",
            f"of={destination}",
            "bs=1M",
            "count=1",
        ],
        f"qemu-img dd first MiB of {image}",
        QEMU_IMG_TIMEOUT,
    )
    try:
        size = destination.stat().st_size
    except OSError as exc:
        raise MkNoaluError(f"cannot stat extracted GPT image {destination}: {exc}") from exc
    if size != FIRST_MIB:
        raise MkNoaluError(
            f"qemu-img dd extracted {size} bytes, expected exactly {FIRST_MIB}"
        )


def parse_gpt_basic_data_partition(first_mib, virtual_size):
    if len(first_mib) != FIRST_MIB:
        raise MkNoaluError(f"GPT probe is {len(first_mib)} bytes, expected exactly {FIRST_MIB}")
    if first_mib[SECTOR_SIZE : SECTOR_SIZE + 8] != b"EFI PART":
        raise MkNoaluError("no GPT header signature at LBA1; the Windows image is not a supported GPT disk")
    entries_lba = struct.unpack_from("<Q", first_mib, SECTOR_SIZE + 72)[0]
    entry_count = struct.unpack_from("<I", first_mib, SECTOR_SIZE + 80)[0]
    entry_size = struct.unpack_from("<I", first_mib, SECTOR_SIZE + 84)[0]
    if entries_lba == 0:
        raise MkNoaluError("GPT partition-entry LBA is zero")
    if entry_count == 0:
        raise MkNoaluError("GPT has zero partition entries")
    if entry_size < 128 or entry_size % 8:
        raise MkNoaluError(f"GPT partition-entry size {entry_size} is invalid")
    entries_start = entries_lba * SECTOR_SIZE
    entries_end = entries_start + entry_count * entry_size
    if entries_end > len(first_mib):
        raise MkNoaluError(
            f"GPT entry table ends at byte {entries_end}, beyond the extracted first MiB"
        )
    candidates = []
    for index in range(entry_count):
        entry_offset = entries_start + index * entry_size
        entry = first_mib[entry_offset : entry_offset + entry_size]
        partition_type = entry[:16]
        if partition_type == EMPTY_GUID:
            continue
        if partition_type != BASIC_DATA_PARTITION_GUID:
            continue
        first_lba, last_lba = struct.unpack_from("<QQ", entry, 32)
        if first_lba == 0 or first_lba > last_lba:
            raise MkNoaluError(
                f"basic-data GPT entry {index} has invalid bounds first={first_lba} last={last_lba}"
            )
        byte_offset = first_lba * SECTOR_SIZE
        byte_size = (last_lba - first_lba + 1) * SECTOR_SIZE
        if byte_offset + byte_size > virtual_size:
            raise MkNoaluError(
                f"basic-data GPT entry {index} ends beyond the virtual disk size"
            )
        name = entry[56:128].decode("utf-16le", errors="replace").split("\x00", 1)[0]
        candidates.append((byte_size, byte_offset, index, name))
    if not candidates:
        raise MkNoaluError("no Microsoft basic-data GPT partition found")
    largest_size = max(row[0] for row in candidates)
    largest = [row for row in candidates if row[0] == largest_size]
    if len(largest) != 1:
        indexes = ", ".join(str(row[2]) for row in largest)
        raise MkNoaluError(
            f"largest basic-data GPT partition is ambiguous; entries {indexes} all have size {largest_size}"
        )
    byte_size, byte_offset, index, name = largest[0]
    return byte_offset, byte_size, index, name


def read_pidfile(pidfile):
    try:
        text = pidfile.read_text(encoding="ascii", errors="replace").strip()
    except OSError as exc:
        raise MkNoaluError(f"cannot read qemu-storage-daemon pidfile {pidfile}: {exc}") from exc
    try:
        pid = int(text, 10)
    except ValueError as exc:
        raise MkNoaluError(f"qemu-storage-daemon pidfile is not numeric: {text!r}") from exc
    if pid <= 1:
        raise MkNoaluError(f"qemu-storage-daemon pidfile has invalid pid {pid}")
    return pid


def wait_export_ready(mountpoint, expected_size, pid):
    deadline = time.monotonic() + EXPORT_READY_TIMEOUT
    last_detail = "not yet exported"
    while time.monotonic() < deadline:
        if not process_alive(pid):
            raise MkNoaluError(
                f"qemu-storage-daemon pid {pid} exited before the FUSE export became ready"
            )
        try:
            st = os.stat(mountpoint)
            if stat.S_ISREG(st.st_mode) and st.st_size == expected_size:
                return
            last_detail = f"size {st.st_size}, expected {expected_size}"
        except OSError as exc:
            last_detail = str(exc)
        time.sleep(0.1)
    raise MkNoaluError(
        f"FUSE export {mountpoint} did not reach exact size {expected_size}: {last_detail}"
    )


class FuseExport:
    def __init__(self, qsd, fusermount, image, mountpoint, pidfile, offset, size):
        self.qsd = qsd
        self.fusermount = fusermount
        self.image = image
        self.mountpoint = mountpoint
        self.pidfile = pidfile
        self.offset = offset
        self.size = size
        self.pid = None
        self.closed = False

    def start(self):
        try:
            self.mountpoint.touch(exist_ok=False)
        except OSError as exc:
            raise MkNoaluError(f"cannot create FUSE mountpoint file {self.mountpoint}: {exc}") from exc
        command = [
            self.qsd,
            "--blockdev",
            "driver=file,node-name=f,filename=" + qemu_option_escape(self.image),
            "--blockdev",
            "driver=qcow2,node-name=disk,file=f",
            "--blockdev",
            f"driver=raw,node-name=part,file=disk,offset={self.offset},size={self.size}",
            "--export",
            "type=fuse,id=exp0,node-name=part,mountpoint="
            + qemu_option_escape(self.mountpoint)
            + ",writable=on",
            "--pidfile",
            str(self.pidfile),
            "--daemonize",
        ]
        try:
            proc = subprocess.Popen(
                command,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                errors="replace",
            )
        except OSError as exc:
            raise MkNoaluError(f"cannot run qemu-storage-daemon: {exc}") from exc

        def recover_pidfile():
            try:
                self.pid = read_pidfile(self.pidfile)
            except MkNoaluError:
                pass

        def reap_after_kill():
            try:
                proc.communicate(timeout=2)
            except subprocess.TimeoutExpired:
                pass

        def fail_start(message):
            cleanup_errors = self.close()
            if cleanup_errors:
                message += "; cleanup after failed start: " + "; ".join(cleanup_errors)
            raise MkNoaluError(message)

        try:
            stdout, stderr = proc.communicate(timeout=STORAGE_DAEMON_TIMEOUT)
        except subprocess.TimeoutExpired:
            proc.kill()
            reap_after_kill()
            recover_pidfile()
            fail_start(
                f"qemu-storage-daemon startup timed out after {STORAGE_DAEMON_TIMEOUT} seconds"
            )
        except BaseException:
            proc.kill()
            reap_after_kill()
            recover_pidfile()
            self.close()
            raise
        if proc.returncode:
            recover_pidfile()
            detail = detail_text(stderr or stdout)
            fail_start(f"qemu-storage-daemon failed ({proc.returncode}): {detail}")
        try:
            self.pid = read_pidfile(self.pidfile)
        except MkNoaluError as exc:
            fail_start(str(exc))
        if not process_alive(self.pid):
            fail_start(f"qemu-storage-daemon pid {self.pid} exited during startup")
        if not self.pid_matches():
            fail_start(
                f"pid {self.pid} from {self.pidfile} is not a qemu-storage-daemon process"
            )
        try:
            wait_export_ready(self.mountpoint, self.size, self.pid)
        except MkNoaluError as exc:
            fail_start(str(exc))

    def pid_matches(self):
        if self.pid is None:
            return False
        try:
            cmdline = Path(f"/proc/{self.pid}/cmdline").read_bytes()
        except OSError:
            return False
        first = cmdline.split(b"\0", 1)[0]
        if b"qemu-storage-daemon" not in first:
            return False
        return os.fsencode(str(self.pidfile)) in cmdline

    def unmount_once(self):
        return run_cleanup_command(
            [self.fusermount, "-u", str(self.mountpoint)], CLEANUP_TIMEOUT
        )

    def terminate_daemon(self):
        errors = []
        if self.pid is None or not process_alive(self.pid):
            return errors
        if not self.pid_matches():
            time.sleep(0.05)
            if not process_alive(self.pid):
                return errors
            errors.append(
                f"not killing pid {self.pid}: qemu-storage-daemon identity check failed"
            )
            return errors
        if process_alive(self.pid):
            try:
                os.kill(self.pid, signal.SIGTERM)
            except ProcessLookupError:
                return errors
            except OSError as exc:
                errors.append(f"cannot SIGTERM qemu-storage-daemon pid {self.pid}: {exc}")
                return errors
        deadline = time.monotonic() + 5
        while process_alive(self.pid) and time.monotonic() < deadline:
            time.sleep(0.05)
        if process_alive(self.pid):
            try:
                os.kill(self.pid, signal.SIGKILL)
            except ProcessLookupError:
                return errors
            except OSError as exc:
                errors.append(f"cannot SIGKILL qemu-storage-daemon pid {self.pid}: {exc}")
                return errors
            deadline = time.monotonic() + 2
            while process_alive(self.pid) and time.monotonic() < deadline:
                time.sleep(0.05)
            if process_alive(self.pid):
                errors.append(f"qemu-storage-daemon pid {self.pid} survived SIGKILL")
            else:
                errors.append(
                    f"qemu-storage-daemon pid {self.pid} required SIGKILL; qcow2 flush completion cannot be certified"
                )
        return errors

    def close(self):
        if self.closed:
            return []
        self.closed = True
        errors = []
        last_detail = ""
        for _attempt in range(3):
            if not os.path.ismount(self.mountpoint):
                break
            rc, detail = self.unmount_once()
            last_detail = detail or f"exit {rc}"
            if rc == 0 and not os.path.ismount(self.mountpoint):
                break
            time.sleep(0.2)
        errors.extend(self.terminate_daemon())
        if os.path.ismount(self.mountpoint):
            rc, detail = self.unmount_once()
            last_detail = detail or last_detail or f"exit {rc}"
        if os.path.ismount(self.mountpoint):
            errors.append(f"cannot unmount FUSE export {self.mountpoint}: {last_detail}")
        return errors


def clear_ntfs_dirty_flag(ntfsfix, mountpoint):
    proc = run_merged(
        [ntfsfix, "-d", str(mountpoint)],
        f"ntfsfix -d {mountpoint}",
        NTFS_TOOL_TIMEOUT,
    )
    output = (proc.stdout or "").strip()
    if not re.search(r"was processed successfully\.?\s*\Z", output):
        raise MkNoaluError(
            "ntfsfix did not end with a successful-processing line: " + detail_text(output)
        )


def extract_hive(ntfscat, mountpoint, destination):
    run_to_file(
        [ntfscat, str(mountpoint), SOFTWARE_HIVE_PATH],
        destination,
        f"ntfscat {SOFTWARE_HIVE_PATH}",
        NTFS_TOOL_TIMEOUT,
    )
    try:
        size = destination.stat().st_size
    except OSError as exc:
        raise MkNoaluError(f"cannot stat extracted hive {destination}: {exc}") from exc
    if size == 0:
        raise MkNoaluError(f"extracted SOFTWARE hive is empty: {destination}")
    return size


def write_hive(ntfscp, mountpoint, patched_hive):
    proc = run_checked(
        [ntfscp, str(mountpoint), str(patched_hive), SOFTWARE_HIVE_PATH],
        f"ntfscp {patched_hive} into the Windows SOFTWARE hive",
        NTFS_TOOL_TIMEOUT,
    )
    # ntfsprogs ntfscp can print ERROR lines and still exit 0 — observed with
    # "ERROR: ntfs_attr_pwrite failed: No space left on device" when the host
    # filesystem could not grow the backing overlay. The readback verification
    # is the final net, but failing here keeps the real cause in the message.
    output = (proc.stderr or "") + (proc.stdout or "")
    for line in output.splitlines():
        if line.strip().upper().startswith("ERROR"):
            raise MkNoaluError(
                f"ntfscp reported an error despite exiting 0: {line.strip()}"
            )


def read_policy_values(hive_path):
    try:
        from Registry import Registry
    except ImportError as exc:
        raise MkNoaluError("python-registry is required for hive verification") from exc
    try:
        key = Registry.Registry(str(hive_path)).open(POLICY_KEY_PATH)
        values = {value.name(): value.value() for value in key.values()}
    except Exception as exc:
        raise MkNoaluError(f"cannot parse policy key in {hive_path}: {exc}") from exc
    missing = [name for name in REQUIRED_POLICY_VALUES if name not in values]
    if missing:
        raise MkNoaluError(
            f"policy key in {hive_path} is missing values: {', '.join(missing)}"
        )
    wrong_types = [
        name for name in REQUIRED_POLICY_VALUES if not isinstance(values[name], int)
    ]
    if wrong_types:
        raise MkNoaluError(
            f"policy key in {hive_path} has non-DWORD values: {', '.join(wrong_types)}"
        )
    return {name: values[name] for name in REQUIRED_POLICY_VALUES}


def patch_enable_lua(hive_path):
    try:
        data = hive_path.read_bytes()
    except OSError as exc:
        raise MkNoaluError(f"cannot read extracted hive {hive_path}: {exc}") from exc
    positions = []
    start = 0
    while True:
        position = data.find(ENABLE_LUA_NAME, start)
        if position < 0:
            break
        positions.append(position)
        start = position + 1
    valid_cells = []
    for position in positions:
        cell_start = position - 24
        if cell_start < 0:
            continue
        cell_size = struct.unpack_from("<i", data, cell_start)[0]
        signature = data[cell_start + 4 : cell_start + 6]
        name_length = struct.unpack_from("<H", data, cell_start + 6)[0]
        data_size = struct.unpack_from("<I", data, cell_start + 8)[0]
        data_type = struct.unpack_from("<I", data, cell_start + 16)[0]
        if not (
            signature == b"vk"
            and name_length == len(ENABLE_LUA_NAME)
            and data_type == REG_DWORD
            and data_size == INLINE_DWORD_DATA_SIZE
        ):
            continue
        allocated_size = -cell_size
        if cell_size >= 0 or allocated_size < 24 + name_length or cell_start + allocated_size > len(data):
            raise MkNoaluError(
                f"EnableLUA vk cell at 0x{cell_start:x} has invalid cell size {cell_size}"
            )
        valid_cells.append(cell_start)
    if len(valid_cells) != 1:
        raise MkNoaluError(
            f"found {len(valid_cells)} valid EnableLUA vk cells among {len(positions)} name occurrences; refusing ambiguity"
        )
    cell_start = valid_cells[0]
    inline_offset = cell_start + 12
    current = struct.unpack_from("<I", data, inline_offset)[0]
    if current != 1:
        raise MkNoaluError(
            f"EnableLUA inline DWORD is {current}, expected 1; refusing unexpected hive state"
        )
    try:
        with hive_path.open("r+b") as handle:
            handle.seek(0, os.SEEK_END)
            if handle.tell() != len(data):
                raise MkNoaluError(f"extracted hive changed size while being patched: {hive_path}")
            handle.seek(inline_offset)
            written = handle.write(struct.pack("<I", 0))
            if written != 4:
                raise MkNoaluError(f"short write while patching EnableLUA in {hive_path}")
            handle.flush()
            os.fsync(handle.fileno())
    except OSError as exc:
        raise MkNoaluError(f"cannot patch extracted hive {hive_path}: {exc}") from exc
    return cell_start


def verify_patched_policy_hive(hive_path, baseline):
    values = read_policy_values(hive_path)
    if values["EnableLUA"] != 0:
        raise MkNoaluError(
            f"EnableLUA is {values['EnableLUA']} in {hive_path}, expected 0"
        )
    changed = [
        name
        for name in NEIGHBOR_POLICY_VALUES
        if values[name] != baseline[name]
    ]
    if changed:
        details = ", ".join(
            f"{name}: {baseline[name]} -> {values[name]}" for name in changed
        )
        raise MkNoaluError(f"neighboring policy values changed in {hive_path}: {details}")
    return values


def parse_args(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--base", type=Path, required=True, help="read-only qcow2 base image")
    parser.add_argument("--output", type=Path, required=True, help="new qcow2 overlay to create")
    parser.add_argument(
        "--workdir",
        type=Path,
        default=None,
        help="scratch directory for hive copies (default: output directory)",
    )
    parser.add_argument("--keep-temp", action="store_true", help="keep the scratch directory")
    args = parser.parse_args(argv)
    args.base = args.base.expanduser().resolve()
    args.output = args.output.expanduser().resolve()
    if args.workdir is None:
        args.workdir = args.output.parent
    else:
        args.workdir = args.workdir.expanduser().resolve()
    return args


def run_pipeline(args):
    tempdir = None
    export = None
    output_created = False
    success = False
    primary_error = None
    cleanup_errors = []
    try:
        step("[1/9] checking host tools, python-registry and base image")
        tools, base_info = validate_prerequisites(args)
        step("prerequisites and base qcow2 format verified")
        try:
            tempdir = Path(tempfile.mkdtemp(prefix="mknoalu-", dir=args.workdir))
        except OSError as exc:
            raise MkNoaluError(f"cannot allocate scratch directory in {args.workdir}: {exc}") from exc

        step("[2/9] creating fresh qcow2 overlay")
        create_output_placeholder(args.output)
        output_created = True
        initialize_overlay(tools["qemu-img"], args.base, args.output, base_info)
        step(f"overlay backing verified: {args.output}")

        step("[3/9] parsing GPT and locating the largest basic-data partition")
        first_mib_path = tempdir / "gpt-first-mib.bin"
        extract_first_mib(tools["qemu-img"], args.output, first_mib_path)
        try:
            first_mib = first_mib_path.read_bytes()
        except OSError as exc:
            raise MkNoaluError(f"cannot read extracted GPT image {first_mib_path}: {exc}") from exc
        offset, size, index, name = parse_gpt_basic_data_partition(
            first_mib, base_info.get("virtual-size", 0)
        )
        step(
            f"Windows partition entry {index} ({name or 'unnamed'}): offset={offset} size={size}"
        )

        step("[4/9] exporting the exact partition slice through qemu-storage-daemon")
        export = FuseExport(
            tools["qemu-storage-daemon"],
            tools["fusermount"],
            args.output,
            tempdir / "ntfs.fuse",
            tempdir / "qemu-storage-daemon.pid",
            offset,
            size,
        )
        export.start()
        step(f"FUSE export ready with exact size {size}")

        step("[5/9] clearing the NTFS dirty flag")
        clear_ntfs_dirty_flag(tools["ntfsfix"], export.mountpoint)

        step("[6/9] extracting, patching and locally verifying the SOFTWARE hive")
        hive = tempdir / "SOFTWARE.hive"
        hive_size = extract_hive(tools["ntfscat"], export.mountpoint, hive)
        baseline = read_policy_values(hive)
        if baseline["EnableLUA"] != 1:
            raise MkNoaluError(
                f"extracted SOFTWARE hive has EnableLUA={baseline['EnableLUA']}, expected 1"
            )
        cell_start = patch_enable_lua(hive)
        verify_patched_policy_hive(hive, baseline)
        patched_sha256 = sha256_file(hive)
        step(
            f"local hive patch verified at vk cell 0x{cell_start:x}; hive size {hive_size}"
        )

        step("[7/9] writing the patched SOFTWARE hive back into the overlay")
        write_hive(tools["ntfscp"], export.mountpoint, hive)

        step("[8/9] re-extracting and verifying the written hive end to end")
        readback = tempdir / "SOFTWARE.readback"
        readback_size = extract_hive(tools["ntfscat"], export.mountpoint, readback)
        if readback_size != hive_size:
            raise MkNoaluError(
                f"readback hive size {readback_size} differs from patched hive size {hive_size}"
            )
        readback_sha256 = sha256_file(readback)
        if readback_sha256 != patched_sha256:
            raise MkNoaluError("readback hive SHA-256 differs from the patched hive")
        verify_patched_policy_hive(readback, baseline)
        step("readback verification passed: EnableLUA=0 and neighbors unchanged")

        step("[9/9] closing the FUSE export and checking the final backing chain")
        close_errors = export.close()
        export = None
        if close_errors:
            raise MkNoaluError("FUSE export cleanup failed: " + "; ".join(close_errors))
        verify_overlay_backing(tools["qemu-img"], args.output, args.base, base_info)
        success = True
        step("final backing chain verified")
    except BaseException as exc:  # noqa: BLE001 - cleanup must run for interruption and every failure
        primary_error = exc
    finally:
        if export is not None:
            try:
                cleanup_errors.extend(export.close())
            except Exception as exc:  # noqa: BLE001 - continue cleanup even if close itself is broken
                cleanup_errors.append(f"FUSE export cleanup raised unexpectedly: {exc!r}")
        if tempdir is not None:
            if args.keep_temp:
                step(f"keeping temporary files in {tempdir}")
            else:
                try:
                    shutil.rmtree(tempdir)
                except FileNotFoundError:
                    pass
                except OSError as exc:
                    cleanup_errors.append(f"cannot remove scratch directory {tempdir}: {exc}")
        if output_created and not success:
            try:
                args.output.unlink()
            except FileNotFoundError:
                pass
            except OSError as exc:
                cleanup_errors.append(f"cannot remove incomplete output {args.output}: {exc}")
    if primary_error is not None:
        for error in cleanup_errors:
            print(f"mknoalu: cleanup warning: {error}", file=sys.stderr)
        raise primary_error
    if cleanup_errors:
        raise MkNoaluError("cleanup failed: " + "; ".join(cleanup_errors))
    step(f"success: {args.output} has EnableLUA=0 verified by hive readback")


def termination_handler(signum, _frame):
    raise MkNoaluError(f"received signal {signum}; cleaning up")


def main(argv=None):
    args = parse_args(argv)
    previous_handlers = {}
    for signum in (signal.SIGHUP, signal.SIGTERM):
        previous_handlers[signum] = signal.getsignal(signum)
        signal.signal(signum, termination_handler)
    try:
        run_pipeline(args)
    except MkNoaluError as exc:
        print(f"mknoalu: error: {exc}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("mknoalu: interrupted", file=sys.stderr)
        return 130
    except Exception as exc:  # noqa: BLE001 - cleanup already ran; report adapter bugs without a traceback cascade
        print(f"mknoalu: internal error: {exc!r}", file=sys.stderr)
        return 1
    finally:
        for signum, previous in previous_handlers.items():
            signal.signal(signum, previous)
    return 0


if __name__ == "__main__":
    sys.exit(main())
