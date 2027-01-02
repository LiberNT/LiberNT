# PROJECT:     LiberNT verification kit
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build QEMU blkdebug rules for scratch disks and exercise them with qemu-io
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>

"""Build QEMU blkdebug rules for scratch disks and exercise them with qemu-io."""

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

EVENT = {"read": "read_aio", "write": "write_aio", "flush": "flush_to_disk"}


def config(op, sector=None, second=False):
    """Fail one request, optionally after the first matching event."""
    if sector is not None and (op == "flush" or sector < 0):
        raise ValueError("sector applies only to reads and writes")
    event = f'event = "{EVENT[op]}"\n'
    text = ""
    if second:
        text = "[set-state]\n" + event + 'state = "1"\nnew_state = "2"\n\n'
    text += "[inject-error]\n" + event
    if second:
        text += 'state = "2"\n'
    if sector is not None:
        text += f'sector = "{sector}"\n'
    text += 'errno = "5"\nonce = "on"\n'
    if op == "flush":
        text += 'iotype = "flush"\n'
    return text


def probe(root, exe, op, second=False, sector=None):
    """Run fresh control and injected processes. Keep their transcripts."""
    name = op + ("-second" if second else "") + (
        "-sector" if sector is not None else ""
    )
    rule = root / (name + ".ini")
    rule.write_text(config(op, sector, second), encoding="ascii")
    verb = "wrote" if op == "write" else "read"
    if op == "flush":
        # A clean block node may skip flush. Dirty it first.
        ops = ["write 0 4096", "flush", "write 4096 4096", "flush"]
        suites = [("flush-command", ops)]
        # qemu-io's flush command prints no error; FUA writes surface one.
        suites.append(
            (
                "flush-fua",
                [
                    "write 0 4096",
                    "write -f 4096 4096",
                    "write -f 8192 4096",
                    "write -f 12288 4096",
                ],
            )
        )
    else:
        ops = [f"{op} {offset} 4096" for offset in (0, 4096, 8192)]
        if sector is None:
            expected = int(second)
        else:
            sector_index = sector // (4096 // 512)
            if sector_index >= len(ops) - 1:
                raise ValueError("probe sector leaves no post-fault request")
            if second and sector_index == 0:
                raise ValueError("second-event sector zero cannot fire in this probe")
            expected = max(int(second), sector_index)
        suites = [("data", ops)]
    logs = []
    for mode, ops in suites:
        for injected in (False, True):
            disk = root / "scratch.raw"
            with disk.open("wb") as f:
                f.truncate(8 << 20)
            args = [exe, "-t", "writeback", "-f", "raw"]
            for step in ops:
                args.extend(["-c", step])
            args.append(
                f"blkdebug:{rule.name}:scratch.raw" if injected else disk.name
            )
            run = subprocess.run(
                args,
                cwd=root,
                env=dict(os.environ, LC_ALL="C"),
                capture_output=True,
                text=True,
                timeout=30,
                check=False,
            )
            logs.append(
                {
                    "mode": mode,
                    "injected": injected,
                    "command": args,
                    "rc": run.returncode,
                    "stdout": run.stdout,
                    "stderr": run.stderr,
                }
            )
    if op == "flush":
        control, fault, fua_control, fua_fault = logs
        error = "write failed: Input/output error"
        before, sep, after = fua_fault["stdout"].partition(error)
        checks = {
            "explicit-control-rc0": control["rc"] == 0,
            "explicit-injected-rc1": fault["rc"] == 1,
            "explicit-control-writes": control["stdout"].count("wrote 4096/4096")
            == 2,
            "explicit-injected-writes": fault["stdout"].count("wrote 4096/4096")
            == 2,
            "fua-control-rc0": fua_control["rc"] == 0,
            "fua-control-four-writes": fua_control["stdout"].count(
                "wrote 4096/4096"
            )
            == 4,
            "fua-injected-rc1": fua_fault["rc"] == 1,
            "fua-injected-three-writes": fua_fault["stdout"].count(
                "wrote 4096/4096"
            )
            == 3,
            "fua-injected-one-error": fua_fault["stdout"].count(error) == 1,
            "fua-injected-no-other-error": fua_fault["stdout"].count("failed")
            == 1,
            "fua-error-at-first-flush": bool(sep)
            and before.count("wrote 4096/4096") == 1,
            "fua-later-flushes-succeed": bool(sep)
            and after.count("wrote 4096/4096") == 2,
        }
    else:
        control, fault = logs
        before = fault["stdout"].split("Input/output error")[0]
        checks = {
            "control-rc0": control["rc"] == 0,
            "injected-rc1": fault["rc"] == 1,
            "control-three-completions": control["stdout"].count(
                verb + " 4096/4096"
            )
            == 3,
            "injected-two-completions": fault["stdout"].count(
                verb + " 4096/4096"
            )
            == 2,
            "injected-one-io-error": fault["stdout"].count("Input/output error")
            == 1,
            "fault-at-selected-position": before.count(verb + " 4096/4096")
            == expected,
        }
    return {
        "case": name,
        "passed": all(checks.values()),
        "checks": checks,
        "runs": logs,
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("operation", choices=[*EVENT, "smoke"])
    ap.add_argument("--sector", type=int, help="sector index in units of 512 bytes")
    ap.add_argument("--second", action="store_true")
    ap.add_argument("--out", type=Path, help="new output file or new smoke directory")
    a = ap.parse_args()
    if a.operation != "smoke":
        try:
            text = config(a.operation, a.sector, a.second)
        except ValueError as err:
            ap.error(str(err))
        if a.out:
            with a.out.open("x", encoding="ascii") as f:
                f.write(text)
        else:
            print(text, end="")
        return 0
    if a.second or a.sector is not None:
        ap.error("smoke runs fixed profiles")
    exe = shutil.which("qemu-io")
    if not exe:
        ap.error("missing qemu-io")
    root = a.out or Path(tempfile.mkdtemp(prefix="blkdebug-", dir="."))
    if a.out:
        root.mkdir()
    rows = []
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        for op, second, sector in [
            ("read", False, None),
            ("write", False, None),
            ("flush", False, None),
            ("write", True, None),
            ("read", False, 8),
        ]:
            row = probe(Path(tmp), exe, op, second, sector)
            rows.append(row)
            print(row["case"], "PASS" if row["passed"] else "FAIL")
            shutil.copyfile(
                Path(tmp) / (row["case"] + ".ini"), root / (row["case"] + ".ini")
            )
    report = root / "report.json"
    report.write_text(json.dumps(rows, indent=2), encoding="utf-8")
    print(report)
    return int(not all(r["passed"] for r in rows))


if __name__ == "__main__":
    sys.exit(main())
