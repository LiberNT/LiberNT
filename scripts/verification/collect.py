# PROJECT:     LiberNT verification kit
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Classify native job logs and record hashes without modifying the kit
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>

"""Classify native job logs and record hashes without modifying the kit."""

import argparse
import hashlib
import json
import re
import sys
from pathlib import Path

from lab import TOOLS


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as handle:
        for data in iter(lambda: handle.read(1024 * 1024), b""):
            h.update(data)
    return h.hexdigest()


def case_insensitive_child(directory, name):
    expected = directory / name
    if expected.exists():
        return expected
    try:
        for sibling in directory.iterdir():
            if sibling.name.lower() == name.lower():
                return sibling
    except OSError:
        pass
    return expected


def status_sibling(path):
    return case_insensitive_child(path.parent, path.stem + ".status")


def classify(path):
    """Require a checked oracle before giving a positive verdict."""
    text = path.read_bytes().replace(b"\x00", b"").decode("utf8", errors="replace")
    lines = [s.strip() for s in text.splitlines() if s.strip()]
    row = {"log": str(path), "sha256": digest(path), "status": "INCOMPLETE"}
    status = status_sibling(path)
    if not status.is_file():
        return row
    marker = status.read_bytes().replace(b"\x00", b"").strip()
    if marker == b"FAILED":
        row["status"] = "FAIL"
    elif lines and marker == b"EXIT_ZERO":
        row["status"] = "REVIEW"
        if path.stem.lower() in ("wal", "crash"):
            sums = re.findall(r"Summary: (\d+) errors out of (\d+) tests", text)
            row["status"] = "INCOMPLETE"
            if len(sums) == 1:
                errors, tests = map(int, sums[0])
                row.update(errors=errors, tests=tests)
                if errors:
                    row["status"] = "FAIL"
                elif tests:
                    row["status"] = "PASS"
    return row


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("kit", type=Path)
    ap.add_argument("--system", required=True, help="OS/build or exact LiberNT SHA")
    ap.add_argument(
        "--expect", nargs="+", required=True, help="run-id/mode, e.g. wal/wal"
    )
    a = ap.parse_args()
    rows = []
    for expected in a.expect:
        if not re.fullmatch(r"[a-zA-Z0-9_-]{1,48}/[a-z0-9]+", expected):
            ap.error("expected run-id/mode")
        run, mode = expected.split("/")
        run_dir = case_insensitive_child(a.kit, "run-" + run)
        path = case_insensitive_child(run_dir, mode + ".log")
        rows.append(
            classify(path)
            if path.is_file()
            else {"log": str(path), "status": "MISSING"}
        )
    binaries = {
        exe: digest(a.kit / exe)
        for exe, _, _ in TOOLS.values()
        if (a.kit / exe).is_file()
    }
    print(
        json.dumps(
            {"system": a.system, "kit_binaries": binaries, "jobs": rows}, indent=2
        )
    )
    if any(row["status"] == "FAIL" for row in rows):
        return 1
    return 0 if all(row["status"] == "PASS" for row in rows) else 2


if __name__ == "__main__":
    sys.exit(main())
