# PROJECT:     LiberNT build tools
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Run local LiberNT lifetime checks
# COPYRIGHT:   Copyright 2026 LiberNT

"""Check a local C/C++ PR delta or audit the tracked source tree."""

import argparse
import json
import math
import os
import re
import signal
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from collections import Counter
from contextlib import contextmanager
from pathlib import Path

try:
    import libernt_checks
except ImportError as exc:
    print(f"Cannot load LiberNT checks: {exc}. Check CPPCHECKDATA_DIR.", file=sys.stderr)
    sys.exit(2)

HERE = Path(__file__).resolve().parent
SOURCES = {".c", ".cc", ".cpp", ".cxx"}
PARSE_ERRORS = {"syntaxError", "unknownMacro", "preprocessorErrorDirective", "internalError",
                "cppcheckError", "unhandledException", "configurationNotChecked", "noValidConfiguration"}
DEFINES = [
    "-Uerrno_t", "-D_WIN32", "-D_WIN64", "-D_M_AMD64", "-D__x86_64__", "-D__clang__", "-D__GNUC__=4",
    "-D__ORDER_LITTLE_ENDIAN__=1234", "-D__ORDER_BIG_ENDIAN__=4321",
    "-D__BYTE_ORDER__=__ORDER_LITTLE_ENDIAN__", "-D__has_builtin(x)=1",
    *("-D__has_" + name + "(x)=0" for name in ("cpp_attribute", "c_attribute", "attribute",
      "declspec_attribute", "feature", "extension", "include_next", "warning")),
]


def git(*args):
    return subprocess.check_output(["git", "--literal-pathspecs", *args])


def changed_sources(ancestor, worktree):
    diff = ["diff", "--no-ext-diff", "--no-textconv", "--find-renames", ancestor]
    if not worktree:
        diff.append("HEAD")
    fields = iter(git(*diff, "--name-status", "-z", "--diff-filter=AMRT").split(b"\0")[:-1])
    for status in fields:
        old = os.fsdecode(next(fields))
        name = os.fsdecode(next(fields)) if status.startswith(b"R") else old
        if Path(name).suffix.lower() not in SOURCES:
            continue
        if status != b"R100":
            yield name, None if status == b"A" else old


def tracked_sources():
    for raw in git("ls-files", "--cached", "-z").split(b"\0"):
        name = os.fsdecode(raw)
        if Path(name).suffix.lower() in SOURCES:
            yield name


def commands(build, database, names):
    if database:
        entries = json.loads(database.read_bytes())
    else:
        entries = json.loads(subprocess.check_output(["ninja", "-C", build, "-t", "compdb"]))
    wanted = {Path(name).resolve(): name for name in names}
    basenames = {path.name for path in wanted}
    selected = {}
    for entry in entries:
        if not entry.get("file"):
            continue
        path = Path(entry["directory"]) / entry["file"]
        if path.suffix.lower() not in SOURCES or path.name not in basenames:
            continue
        name = wanted.get(path.resolve())
        if name and (entry.get("command") or entry.get("arguments")):
            selected.setdefault(name, entry)
    return selected


@contextmanager
def analysis_deadline(timeout):
    """Bound both the CLI and the Python dump analysis on POSIX."""
    if timeout is None or not hasattr(signal, "setitimer"):
        yield
        return

    def expired(signum, frame):
        raise subprocess.TimeoutExpired("cppcheck", timeout)

    if signal.getitimer(signal.ITIMER_REAL)[0]:
        raise RuntimeError("another real-time alarm is active")
    previous = signal.signal(signal.SIGALRM, expired)
    try:
        signal.setitimer(signal.ITIMER_REAL, timeout)
        yield
    finally:
        signal.setitimer(signal.ITIMER_REAL, 0)
        signal.signal(signal.SIGALRM, previous)


def analyze(name, contents, entry, flags, record_resets=False, timeout=None):
    source = Path(name)
    with tempfile.TemporaryDirectory(prefix="libernt-check-") as directory, analysis_deadline(timeout):
        tmp = Path(directory).resolve()
        copy = tmp / source.name
        copy.write_bytes(contents)
        project = tmp / "compile_commands.json"
        project.write_text(json.dumps([dict(entry, file=str(copy))]))
        result = subprocess.run([
            "cppcheck", "--project=" + str(project), "--dump", "--xml", "--quiet",
            "--platform=win64", "--max-configs=1", "--typedef-max-time=1", "--library=" + str(HERE / "libernt.cfg"),
            "-I" + str(source.resolve().parent), *DEFINES, *flags,
        ], check=False, capture_output=True, timeout=timeout)
        if result.returncode:
            raise RuntimeError((result.stdout + result.stderr).decode(errors="replace")[:1000])
        errors = ET.fromstring(result.stderr).find("errors")
        if errors is None:
            raise ValueError("missing cppcheck results")
        for error in errors:
            if error.get("id") in PARSE_ERRORS or error.get("severity") == "internal":
                raise RuntimeError(error.get("msg", "cppcheck failed"))
        findings = set()

        def report(token, severity, message, addon, rule):
            if Path(token.file).resolve() != copy:
                return
            scope = token.scope
            while scope and scope.type != "Function":
                scope = scope.nestedIn
            function = scope.className if scope else ""
            findings.add((token.linenr, severity, rule, message, function, token.str))

        libernt_checks.run_checks(str(copy) + ".dump", report, record_resets)
        return sorted(findings)


def new_findings(name, old, ancestor, entry, worktree, flags, timeout=None):
    contents = Path(name).read_bytes() if worktree else git("show", "HEAD:" + name)
    previous = git("show", ancestor + ":" + old) if old else b""
    if previous == contents:
        return
    results = analyze(name, contents, entry, flags, record_resets=True, timeout=timeout)
    current = [f for f in results if f[2] != "outputReset"]
    if not current:
        return
    baseline = Counter()
    resets = Counter()
    if previous:
        for finding in analyze(name, previous, entry, flags, record_resets=True, timeout=timeout):
            if finding[2] == "outputReset":
                resets[finding[3:]] += 1
                continue
            baseline[finding[1:]] += 1
    resets.subtract(f[3:] for f in results if f[2] == "outputReset")
    for finding in current:
        key = finding[1:]
        if baseline[key]:
            baseline[key] -= 1
        elif finding[2] == "danglingOutParam" and resets[finding[3:]] > 0:
            resets[finding[3:]] -= 1
            yield finding[0], "error", finding[2], finding[3]
        else:
            yield finding[:4]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--base", help="local target ref (default upstream/master)")
    mode.add_argument("--audit-tree", action="store_true",
                      help="check every tracked C/C++ source in the working tree without a baseline")
    parser.add_argument("--advisories", action="store_true", help="also show advisory diagnostics")
    parser.add_argument("--worktree", action="store_true", help="include tracked local edits")
    parser.add_argument("--timeout", type=float, default=120,
                        help="cppcheck analysis limit per file in seconds (default 120)")
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--build-dir", type=Path, help="amd64 Ninja build (default output-Clang-amd64-debug)")
    group.add_argument("--compdb", type=Path, help="existing compile_commands.json for this checkout")
    args = parser.parse_args()
    if not math.isfinite(args.timeout) or args.timeout <= 0:
        parser.error("--timeout requires a finite positive number of seconds")
    if args.audit_tree and args.worktree:
        parser.error("--audit-tree already reads the working tree")
    root = Path(os.fsdecode(git("rev-parse", "--show-toplevel")).rstrip("\n"))
    build = args.build_dir.resolve() if args.build_dir else root / "output-Clang-amd64-debug"
    database = args.compdb.resolve() if args.compdb else None
    os.chdir(root)
    if args.audit_tree:
        sources = dict.fromkeys(tracked_sources())
    else:
        ancestor = git("merge-base", args.base or "upstream/master", "HEAD").decode().strip()
        sources = dict(changed_sources(ancestor, args.worktree))
    if not sources:
        if args.audit_tree:
            print("No tracked C/C++ sources to audit.", file=sys.stderr)
            return 2
        print("No changed C/C++ sources in the delta.")
        return 0
    entries = commands(build, database, sources)
    incomplete = missing = errors = warnings = 0
    version = subprocess.check_output(["cppcheck", "--version"], text=True)
    flags = []
    if tuple(map(int, re.findall(r"\d+", version)[:2])) >= (2, 21):
        flags = ["--check-level=reduced", "--no-check-headers"]
    for index, (name, old) in enumerate(sources.items()):
        if args.audit_tree and index % 100 == 0:
            print(f"Audit: {index}/{len(sources)} processed, next: {name}", file=sys.stderr)
        try:
            if name not in entries:
                missing += 1
                raise RuntimeError("no compile command in this configuration")
            if args.audit_tree:
                source = Path(name)
                if source.is_symlink() or not source.is_file():
                    raise RuntimeError("expected a regular source file in the checkout")
                findings = analyze(name, source.read_bytes(), entries[name], flags, timeout=args.timeout)
            else:
                findings = new_findings(name, old, ancestor, entries[name], args.worktree, flags, args.timeout)
            for line, level, rule, message, *_ in findings:
                errors += level == "error"
                warnings += level == "warning"
                if level == "warning" and not args.advisories:
                    continue
                print(f"{name}:{line}: {level}: {message} [libernt_checks-{rule}]")
        except subprocess.TimeoutExpired:
            print(f"{name}: analysis incomplete: cppcheck timed out after {args.timeout:g} seconds", file=sys.stderr)
            incomplete += 1
        except (OSError, RuntimeError, ValueError, OverflowError, ET.ParseError, subprocess.CalledProcessError) as exc:
            print(f"{name}: analysis incomplete: {exc}", file=sys.stderr)
            incomplete += 1
    if args.audit_tree:
        print(f"Audit: tracked={len(sources)} analyzed={len(sources) - incomplete} "
              f"incomplete={incomplete} missing_commands={missing} errors={errors} warnings={warnings}")
    return 2 if incomplete else int(errors > 0)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError) as exc:
        print(f"Cannot run LiberNT checks: {exc}", file=sys.stderr)
        sys.exit(2)
