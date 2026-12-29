# PROJECT:     LiberNT verification kit
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Shared QEMU process and guest result handling
# COPYRIGHT:   Copyright 2026 LiberNT

import datetime
import hashlib
import json
import os
from pathlib import Path
import subprocess
import time

REQUIRED_RESULT_FILES = (
    "/RESULTS/DONE.TXT",
    "/RESULTS/job.exitcode",
    "/RESULTS/job.stdout.txt",
    "/RESULTS/job.stderr.txt",
    "/RESULTS/job.status",
    "/RESULTS/launcher.log",
)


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


def qemu_pid_matches(pid, pidfile):
    try:
        argv = Path(f"/proc/{pid}/cmdline").read_bytes().split(b"\0")
    except OSError:
        return False
    return bool(argv) and b"qemu-system" in argv[0] and str(pidfile).encode() in argv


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


def start_guest(command, pidfile, launch_log, error_type):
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
            raise error_type(f"QEMU did not start: {exc}") from exc
    if proc.returncode:
        try:
            detail = launch_log.read_text(errors="replace").strip()
        except OSError:
            detail = ""
        raise error_type(f"QEMU did not start ({proc.returncode}): {detail}")
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        try:
            pid = int(pidfile.read_text().strip())
            if qemu_pid_matches(pid, pidfile):
                break
        except (OSError, ValueError):
            time.sleep(0.1)
    else:
        raise error_type("QEMU started but its pidfile/process ownership is missing")
    try:
        Path(f"/proc/{pid}/oom_score_adj").write_text("1000\n")
    except OSError:
        pass
    return pid


def prepare_results_dir(path, error_type):
    if path.exists() and not path.is_dir():
        raise error_type(f"results path exists and is not a directory: {path}")
    path.mkdir(parents=True, exist_ok=True)
    try:
        next(path.iterdir())
    except StopIteration:
        return
    raise error_type(f"results directory must be empty or absent: {path}")


def file_sha256_map(results_dir, harvest_dir, logs):
    mapping = {}
    for path in sorted(harvest_dir.rglob("*")) if harvest_dir.is_dir() else []:
        if path.is_file():
            rel = path.relative_to(results_dir).as_posix()
            try:
                mapping[rel] = sha256_file(path)
            except OSError:
                mapping[rel] = "<unreadable>"
    for name in logs:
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


def wait_pid_exit(pid, seconds, interval):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if not process_alive(pid):
            return True
        time.sleep(interval)
    return not process_alive(pid)
