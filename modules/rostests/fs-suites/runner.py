"""Run ordinary filesystem operations on a disposable Windows or LiberNT volume."""
import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent
FSP = [str(ROOT / "winfsp-tests-x64.exe"), "--external", "--resilient"]
PYTHON = [sys.executable, "-B", "-u"]
RENAME = """rename_standby_test rename_ex_test exec_rename_test exec_rename_dir_test
stream_rename_flipflop_test rename_test rename_backslash_test rename_open_test
rename_caseins_test rename_flipflop_test rename_mmap_test""".split()
ISSUES = {"FS-01": ["replace"] + RENAME, "FS-02": ["fsx"], "FS-03": ["fsx"],
          "FS-04": ["stream02"], "FS-05": ["rdwr_mmap_test"],
          "FS-07": ["stream_dirnotify_test"], "FS-10": RENAME[:5]}
EXCLUDE = set("""create_sd_test create_notraverse_test create_backup_test create_restore_test
delete_access_test getsecurity_test setsecurity_test stream_create_sd_test
stream_getsecurity_test stream_setsecurity_test setvolinfo_test flush_volume_test""".split())


def cases(suite, case, issue):
    selected = ISSUES[issue] if issue else [case] if case else None
    commands = {"fsx": ["fsx", [str(ROOT / "fsx.exe"), "-S", "12345", "-N", "5000", "test", "xxxxxx"]],
                "replace": ["rename", PYTHON + [str(ROOT / "replace.py")]]}
    for prefix, folder, count in [("base", "t/base", 10), ("stream", "t-streams/streams", 3)]:
        for n in range(count):
            script = ROOT / folder / f"{n:02}.t"
            commands[f"{prefix}{n:02}"] = ["winfstest", PYTHON + [str(script), "."]]
    if (selected and any(key not in commands for key in selected)) or (
            not selected and suite in ("all", "winfsp", "rename")):
        names = subprocess.check_output(FSP + ["--list"], text=True, timeout=30).split()
        if not names or len(names) != len(set(names)) or any(
                not re.fullmatch("[a-z0-9_]+_test", name) for name in names):
            raise ValueError("Invalid WinFsp inventory")
        for name in sorted(names, key=lambda key: "rename" in key):
            if name not in EXCLUDE:
                commands[name] = ["winfsp", FSP + [name]]
    if selected:
        unknown = set(selected) - commands.keys()
        if unknown:
            raise ValueError(f"Unavailable case(s) {sorted(unknown)}")
        return {name: commands[name] for name in selected}
    return {key: value for key, value in commands.items()
            if suite in ("all", value[0]) or (suite == "rename" and key in RENAME)}


def verdict(name, suite, code, log):
    if suite == "winfstest":
        tests = re.findall(r"^(not )?ok (\d+)\b", log, re.M)
        checks = {number: "fail" if bad else "pass" for bad, number in tests}
        if (code or not tests or re.findall(r"^1\.\.(\d+)$", log, re.M) != [str(len(tests))]
                or [int(n) for _, n in tests] != list(range(1, len(tests) + 1))):
            return "incomplete", checks
        return ("fail" if "fail" in checks.values() else "pass"), checks
    if suite == "winfsp":
        matches = re.findall(r"^" + re.escape(name) + r"\.+ +(\w+)", log, re.M)
        if matches in (["KO"], ["FAIL"], ["FAILED"]):
            return "fail", {}
        if matches == ["SKIP"] and not code:
            return "skip", {}
        passed = matches == ["OK"] and "--- COMPLETE ---" in log
    elif suite == "fsx":
        if "READ BAD DATA" in log or "LOG DUMP" in log:
            return "fail", {}
        passed = bool(re.search(r"All operations - \d+ - completed A-OK!", log))
    else:
        if code:
            return "fail", {}
        passed = "REPLACE OK" in log
    return ("pass" if passed and not code else "incomplete"), {}


def volume(path):
    kernel = ctypes.windll.kernel32
    fs = ctypes.create_unicode_buffer(64)
    serial = ctypes.c_uint32()
    if not kernel.GetVolumeInformationW(path.anchor, None, 0, ctypes.byref(serial),
                                        None, None, fs, len(fs)):
        raise ctypes.WinError()
    return fs.value.upper(), serial.value


def validate(scratch, results, system):
    if (not scratch.is_absolute() or not re.fullmatch(r"[A-Za-z]:", scratch.drive)
            or len(scratch.parts) != 2 or not re.fullmatch(r"[\w -]+", scratch.name)
            or scratch.name.endswith(" ")):
        raise ValueError(r"Use a new directory directly under a scratch drive, e.g. D:\fscheck")
    if scratch.drive.lower() in (system.drive.lower(), results.drive.lower()):
        raise ValueError("Use separate scratch and system/results volumes")
    if scratch.exists() or scratch.is_symlink():
        raise ValueError("Scratch directory already exists")


def save(path, report):
    temp = path.with_suffix(".tmp")
    with temp.open("w", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2)
        stream.flush()
        os.fsync(stream.fileno())
    os.replace(temp, path)


def execute(name, suite, command, scratch, results):
    directory = scratch / name
    directory.mkdir()
    path = results / (name + ".txt")
    with path.open("wb") as log:
        try:
            code = subprocess.run(command, cwd=directory, stdout=log,
                                  stderr=subprocess.STDOUT, timeout=90).returncode
        except subprocess.TimeoutExpired:
            return {"status": "timeout"}
    status, checks = verdict(name, suite, code, path.read_text(errors="replace"))
    return {"status": status, "exit": code, "checks": checks}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scratch", type=Path)
    parser.add_argument("--results", type=Path, default=ROOT / "RESULTS")
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--suite", choices=["all", "fsx", "rename", "winfstest", "winfsp"])
    group.add_argument("--case")
    group.add_argument("--issue", choices=sorted(ISSUES))
    args = parser.parse_args()
    scratch = args.scratch
    output = args.results.resolve()
    system = Path(os.environ["SystemRoot"]).resolve()
    validate(scratch, output, system)
    fs, serial = volume(scratch)
    if serial in (volume(output)[1], volume(system)[1]):
        raise ValueError("Scratch volume aliases the system or results volume")
    if fs not in {"NTFS", "FAT32", "EXFAT", "BTRFS", "F2FS"}:
        raise ValueError(f"Unsupported filesystem {fs}")
    free = shutil.disk_usage(scratch.anchor).free
    if free < 32 * 1024**2:
        raise ValueError("Less than 32 MiB free on scratch drive")
    hashes = json.loads((ROOT / "hashes.json").read_text())
    for filename, expected in hashes.items():
        if hashlib.sha256((ROOT / filename).read_bytes()).hexdigest() != expected:
            raise ValueError(f"Package changed: {filename}")
    ctypes.windll.kernel32.SetErrorMode(3)
    jobs = cases(args.suite or "all", args.case, args.issue)
    scratch.mkdir()
    output.mkdir(parents=True, exist_ok=True)
    results = Path(tempfile.mkdtemp(prefix=fs + "-", dir=output))
    print("Results", results)
    rows = {key: {"status": "missing"} for key in jobs}
    report = {"filesystem": fs, "free": free, "os": list(sys.getwindowsversion()),
              "hashes": hashes, "cases": rows}
    for index, (name, (suite, command)) in enumerate(jobs.items(), 1):
        rows[name] = {"status": "interrupted"}
        save(results / "report.json", report)
        print(f"[{index}/{len(jobs)}] {name}", flush=True)
        rows[name] = execute(name, suite, command, scratch, results)
        save(results / "report.json", report)
        print(rows[name]["status"])
    summary = "\n".join(f"{item['status']:12} {name}" for name, item in rows.items())
    (results / "summary.txt").write_text(summary + "\n")
    print("Results", results)
    return int(any(item["status"] != "pass" for item in rows.values()))


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        print(error, file=sys.stderr)
        sys.exit(2)
