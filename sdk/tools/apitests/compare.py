#!/usr/bin/env python3
# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Compare two API test runs check by check
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
"""Per-check comparison of two API test runs (ReactOS/LiberNT apitests and Wine-style tests).

A run is either the raw output of an apitest executable (one test per invocation, run with
WINETEST_REPORT_SUCCESS=1 so that passing checks print "Test succeeded" too) or the XML that
sdk/tools/regtests2xml produces from the "ROSREGTEST" lines this script can emit.

Every output line "File.c:LINE: message" is one check occurrence:
    Test failed: ...        -> failed     (detail = the message)
    Test succeeded          -> ok
    Tests skipped: ...      -> skipped
    Test marked todo: ...   -> todo
    anything else           -> a value line printed with trace(): compared by text
A check is identified by (test, File.c, LINE, n-th occurrence of that line in the test).

usage:
  compare.py [options] BASELINE RUN        compare two runs (raw or XML on either side)
  compare.py --to-xml [--test NAME] RUN OUT.xml
                                          write the baseline XML of a raw run (regtests2xml's format)
  compare.py --regtest-lines [--test NAME] FILE
                                          print ROSREGTEST lines for regtests2xml (one per check)
  compare.py --hash FILE.exe               print the hash used in the baseline file name
  compare.py --summary FILE                print the per-test totals of one run
options:
  --test NAME      the test name for a raw run that has no summary line (a crash)
  --ignore-values  compare statuses only, not the text of value lines
  --max-diffs N    stop printing differences after N (default 200; all are counted)
  --quiet          print only the summary line

Exit status: 0 when the runs are the same, 1 when they differ, 2 on a usage or parse error.

Baseline layout: modules/rostests/apitests/<dll>/baselines/<sha256 of the exe, first 16 hex>.{win11,libernt}.xml
Only the XML is committed; the raw text stays on the machine that ran the test.
"""

import hashlib
import re
import sys
import xml.etree.ElementTree as ElementTree

STATUS_FAILED = "failed"
STATUS_OK = "ok"
STATUS_SKIPPED = "skipped"
STATUS_TODO = "todo"
STATUS_VALUE = "value"
STATUS_MUTED = "muted"
XML_RESULT_RE = re.compile(r"^(success|failed|skipped)\b:?[ \t]*", re.I)

LINE_RE = re.compile(r"^(?:[^:\s]+:)?(?P<file>[A-Za-z0-9_.\\/-]+\.[ch]):(?P<line>\d+):\s?(?P<msg>.*)$")
SUMMARY_RE = re.compile(r"^(?P<test>\w+): (?P<executed>\d+) tests executed \((?P<middle>.*)\), (?P<skipped>\d+) skipped")
CRASH_RE = re.compile(r"^Unhandled exception", re.I)
REGTEST_TEST_RE = re.compile(r"^(?P<test>[^/]+)/(?P<file>[^:]+):(?P<line>\d+)#(?P<n>\d+)$")


def classify(msg):
    """Returns (status, detail) for one output line's message."""
    if msg.startswith("Test failed inside todo block"):
        return STATUS_TODO, msg
    if msg.startswith("Test failed"):
        return STATUS_FAILED, msg[len("Test failed:"):].strip()
    if msg.startswith("Test succeeded"):
        return STATUS_OK, ""
    if msg.startswith("Tests skipped"):
        return STATUS_SKIPPED, msg[len("Tests skipped:"):].strip()
    if msg.startswith("Test marked todo"):
        return STATUS_TODO, msg[len("Test marked todo:"):].strip()
    if msg.startswith("Line has been silenced"):
        return STATUS_MUTED, msg
    if CRASH_RE.match(msg):
        return STATUS_FAILED, msg
    return STATUS_VALUE, msg


def parse_xml_result(text, succeeded):
    """Returns (status, detail) for a <testresult>: the regtests2xml result word plus optional detail text."""
    match = XML_RESULT_RE.match(text)
    word = match.group(1).lower() if match else ""
    detail = text[match.end():] if match else text
    if word == "skipped":
        return STATUS_SKIPPED, detail
    if word == "failed":
        return STATUS_FAILED, detail
    if word == "success":
        return (STATUS_VALUE, detail) if detail else (STATUS_OK, "")
    # not the vocabulary: the whole text is the message of a failing check unless marked succeeded
    return (STATUS_OK, "") if succeeded and not detail else (STATUS_FAILED, text)


class Run(object):
    """Checks of one run: key (test, file, line, n) -> (status, detail); plus per-test totals."""

    def __init__(self, name):
        self.name = name
        self.checks = {}
        self.tests = {}
        self.order = []


def parse_raw(path, default_test=None):
    run = Run(path)
    entries = []
    pending = []
    with open(path, "r", encoding="utf-8", errors="replace") as handle:
        for raw in handle:
            line = raw.rstrip("\r\n")
            match = SUMMARY_RE.match(line)
            if match:
                test = match.group("test")
                middle = match.group("middle")
                failures = re.search(r"(\d+) failures?", middle)
                totals = run.tests.setdefault(test, {"executed": 0, "failed": 0, "skipped": 0})
                totals["executed"] += int(match.group("executed"))
                totals["failed"] += int(failures.group(1)) if failures else 0
                totals["skipped"] += int(match.group("skipped"))
                entries.extend(((test,) + key[1:], value) for key, value in pending)
                pending = []
                continue
            match = LINE_RE.match(line)
            if not match:
                continue
            status, detail = classify(match.group("msg"))
            if status == STATUS_MUTED:
                continue
            key = (default_test or "", match.group("file").replace("\\", "/").split("/")[-1], int(match.group("line")))
            pending.append((key, (status, detail)))
    if pending:
        test = default_test or "<crash>"
        run.tests.setdefault(test, {"executed": len(pending), "failed": 0, "skipped": 0})
        entries.extend(((test,) + key[1:], value) for key, value in pending)
    return _number(run, entries)


def _number(run, entries):
    """Keys every check as (test, file, line, n): n counts the checks at that line in output order."""
    counts = {}
    for key, value in entries:
        n = counts.get(key, 0)
        full = key + (n,)
        run.checks[full] = value
        run.order.append(full)
        counts[key] = n + 1
    return run


def parse_xml(path):
    run = Run(path)
    tree = ElementTree.parse(path)
    for result in tree.getroot().iter("testresult"):
        name = result.get("testname") or ""
        succeeded = (result.get("succeeded") or "true").lower() == "true"
        status, detail = parse_xml_result((result.get("result") or "").strip(), succeeded)
        match = REGTEST_TEST_RE.match(name)
        if match:
            key = (match.group("test"), match.group("file"), int(match.group("line")), int(match.group("n")))
        else:
            key = (name, "", 0, 0)
        run.checks[key] = (status, detail)
        totals = run.tests.setdefault(key[0], {"executed": 0, "failed": 0, "skipped": 0})
        if status == STATUS_SKIPPED:
            totals["skipped"] += 1
        else:
            totals["executed"] += 1
            if status == STATUS_FAILED:
                totals["failed"] += 1
    run.order = list(run.checks)
    return run


def load(path, default_test=None):
    with open(path, "rb") as handle:
        head = handle.read(256).lstrip()
    if head.startswith(b"<"):
        return parse_xml(path)
    return parse_raw(path, default_test)


def regtest_entries(path, default_test=None):
    """(testname, result) per check in output order, in regtests2xml's vocabulary
    (succeeded = the result starts with "Success"); the detail text follows after a colon."""
    run = parse_raw(path, default_test)
    out = []
    for key in run.order:
        test, source, line, n = key
        status, detail = run.checks[key]
        if status == STATUS_FAILED:
            result = "Failed"
        elif status == STATUS_SKIPPED:
            result = "Skipped"
        else:
            result = "Success"
        if status != STATUS_OK and detail:
            result += ": " + detail[:100]
        out.append(("%s/%s:%d#%d" % (test or default_test or "test", source, line, n), result))
    return out


def regtest_lines(path, default_test=None):
    return ["ROSREGTEST:|%s)| Status: %s" % entry for entry in regtest_entries(path, default_test)]


def xml_escape(text):
    return text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace('"', "&quot;")


def write_xml(path, entries):
    """Writes the same XML as sdk/tools/regtests2xml (in run order, with escaped attributes)."""
    succeeded = sum(1 for _, result in entries if result.startswith("Success"))
    failed = len(entries) - succeeded
    rate = succeeded * 100 // len(entries) if entries else 100
    lines = ['<?xml version="1.0" encoding="iso-8859-1" ?>', "",
             '<testresults success_rate="%d" succeeded_total="%d" failed_total="%d">' % (rate, succeeded, failed)]
    for name, result in entries:
        lines.append('<testresult testname="%s" succeeded="%s" result="%s">' % (
            xml_escape(name), "true" if result.startswith("Success") else "false", xml_escape(result)))
        lines.append("</testresult>")
    lines.append("</testresults>")
    text = "\n".join(lines) + "\n"
    if path == "-":
        sys.stdout.write(text)
    else:
        with open(path, "w", encoding="iso-8859-1", errors="replace") as handle:
            handle.write(text)


def fmt(key):
    test, source, line, n = key
    return "%s:%s:%d#%d" % (test, source, line, n)


def same_status(before, after):
    """Whether two entries have the same status; a value line is a passing check in XML."""
    first, second = before[0], after[0]
    if first == second:
        return True
    return {first, second} <= {STATUS_VALUE, STATUS_OK}


def compare(baseline, run, ignore_values, max_diffs, quiet):
    keys = sorted(set(baseline.checks) | set(run.checks), key=lambda k: (k[0], k[2], k[1], k[3]))
    status_diffs = 0
    value_diffs = 0
    missing = 0
    printed = 0
    for key in keys:
        before = baseline.checks.get(key)
        after = run.checks.get(key)
        if before == after:
            continue
        if before is None or after is None:
            missing += 1
            kind = "MISSING in %s" % ("baseline" if before is None else "run")
        else:
            if not same_status(before, after):
                status_diffs += 1
                kind = "STATUS"
            elif before[0] == STATUS_VALUE or after[0] == STATUS_VALUE:
                if ignore_values:
                    continue
                value_diffs += 1
                kind = "VALUE"
            else:
                # same status, different text (a failing check with other values, a skip with another reason)
                if ignore_values and (before[0] != STATUS_FAILED or not before[1].strip() or not after[1].strip()):
                    continue
                value_diffs += 1
                kind = "TEXT"
        printed += 1
        if not quiet and printed <= max_diffs:
            print("%s  %s\n    baseline: %s\n    run:      %s" % (kind, fmt(key), describe(before), describe(after)))
    if not quiet and printed > max_diffs:
        print("... %d more differences not shown" % (printed - max_diffs))
    total = status_diffs + value_diffs + missing
    print("%s vs %s: %d checks in baseline, %d in run, %d status differences, %d value differences, %d missing; %s" % (
        baseline.name, run.name, len(baseline.checks), len(run.checks), status_diffs, value_diffs, missing,
        "IDENTICAL" if total == 0 else "DIFFERENT"))
    return total


def describe(entry):
    if entry is None:
        return "-"
    status, detail = entry
    return "%s%s" % (status, (" '" + detail + "'") if detail else "")


def summary(run):
    tests = sorted(run.tests) or sorted(set(k[0] for k in run.checks))
    for test in tests:
        counts = {}
        for key, value in run.checks.items():
            if key[0] == test:
                counts[value[0]] = counts.get(value[0], 0) + 1
        totals = run.tests.get(test, {})
        print("%s: %s%s" % (test, ", ".join("%s=%d" % (s, counts[s]) for s in (STATUS_OK, STATUS_FAILED, STATUS_SKIPPED, STATUS_VALUE) if s in counts),
                            ", summary=%s" % totals if totals else ""))


def file_hash(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()[:16]


def main(argv):
    default_test = None
    ignore_values = False
    max_diffs = 200
    quiet = False
    positional = []
    mode = "compare"
    i = 0
    while i < len(argv):
        arg = argv[i]
        if arg == "--test":
            i += 1
            default_test = argv[i] if i < len(argv) else None
        elif arg == "--ignore-values":
            ignore_values = True
        elif arg == "--quiet":
            quiet = True
        elif arg == "--max-diffs":
            i += 1
            max_diffs = int(argv[i])
        elif arg in ("--regtest-lines", "--hash", "--summary", "--to-xml"):
            mode = arg[2:]
        elif arg in ("-h", "--help"):
            print(__doc__)
            return 0
        elif arg.startswith("-"):
            print("unknown option %s" % arg, file=sys.stderr)
            return 2
        else:
            positional.append(arg)
        i += 1

    if mode == "hash":
        if len(positional) != 1:
            print("--hash needs one file", file=sys.stderr)
            return 2
        print(file_hash(positional[0]))
        return 0
    if mode == "to-xml":
        if len(positional) != 2:
            print("--to-xml needs the raw run and the output file (- for stdout)", file=sys.stderr)
            return 2
        write_xml(positional[1], regtest_entries(positional[0], default_test))
        return 0
    if mode in ("regtest-lines", "summary"):
        if len(positional) != 1:
            print("%s needs one file" % ("--" + mode), file=sys.stderr)
            return 2
        if mode == "regtest-lines":
            for line in regtest_lines(positional[0], default_test):
                print(line)
        else:
            summary(parse_raw(positional[0], default_test))
        return 0
    if len(positional) != 2:
        print(__doc__)
        return 2
    try:
        baseline = load(positional[0], default_test)
        run = load(positional[1], default_test)
    except (IOError, OSError, ElementTree.ParseError) as error:
        print("cannot read: %s" % error, file=sys.stderr)
        return 2
    return 1 if compare(baseline, run, ignore_values, max_diffs, quiet) else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
