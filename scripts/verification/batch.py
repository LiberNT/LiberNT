# PROJECT:     LiberNT verification kit
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build a reusable native CMD batch from a reviewed selection of test jobs
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>

"""Build a reusable, native CMD batch from a reviewed selection of test jobs."""

import argparse
import sys
from pathlib import Path

from lab import filename, generate


def prepare(args):
    jobs = {"query": generate(argparse.Namespace(tool="query"))}
    common = {"os": "libernt", "disposable": args.disposable, "case": None}
    for profile in args.portable:
        if profile == "fs":
            tool, mode = "fs", "quiet"
        elif profile == "traffic":
            tool, mode = "traffic", "loopback"
        else:
            tool, mode = "sqlite", profile
        jobs[profile] = generate(
            argparse.Namespace(tool=tool, mode=mode, run_id=profile, **common)
        )
    for index, exe in enumerate(args.apps):
        name = f"app-{index + 1}"
        jobs[name] = generate(
            argparse.Namespace(
                tool="app",
                mode=args.layer,
                run_id=name,
                os="win11",
                disposable=args.disposable,
                target=filename(exe, "exe"),
            )
        )
    if len(jobs) == 1:
        raise ValueError("select --portable or --apps")
    lines = [
        "@echo off",
        "setlocal EnableExtensions DisableDelayedExpansion",
        'cd /d "%~dp0" || exit /b 2',
        'mkdir "batch-results" || exit /b 2',
        'set "RC=0"',
    ]
    for name in jobs:
        lines.extend(
            [
                f'call {name}.cmd >"batch-results\\{name}.txt" 2>&1',
                'set "LAST=%ERRORLEVEL%"',
                f'echo {name} %LAST% >>"batch-results\\codes.txt"',
                'if not "%LAST%"=="0" set "RC=1"',
            ]
        )
    jobs["run"] = lines + ["exit /b %RC%"]
    return jobs


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("directory", type=Path, help="a new kit directory")
    ap.add_argument("--portable", nargs="+", choices=["wal", "crash", "fs", "traffic"], default=[])
    ap.add_argument("--apps", nargs="+", default=[], help="Win11 self-testing EXEs")
    ap.add_argument("--layer", choices=["basics", "lowres", "cuzz"], default="basics")
    ap.add_argument("--disposable", action="store_true")
    args = ap.parse_args()
    try:
        jobs = prepare(args)
        args.directory.mkdir()
    except (OSError, ValueError) as error:
        ap.error(str(error))
    for name, lines in jobs.items():
        with (args.directory / (name + ".cmd")).open(
            "x", encoding="ascii", newline="\r\n"
        ) as out:
            out.write("\n".join(lines) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
