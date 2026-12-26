#!/usr/bin/env python3
# PROJECT:     LiberNT build tools
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Run the Clang static analyzer and aggregate SARIF reports
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import json
import os
from pathlib import Path, PurePosixPath
import re
import shlex
import shutil
import signal
import subprocess
import sys
import time

VALUE_OUTPUT_FLAGS = {"-o", "-MF", "-MT", "-MQ"}
JOINED_VALUE_OUTPUT_FLAGS = ("-MF", "-MT", "-MQ", "-o")
DROP_FLAGS = {"-c", "-MD", "-MMD"}
COMPILER_WRAPPERS = {"ccache", "sccache"}


def normalize_path(path):
    return Path(os.path.normpath(str(path)))


def absolute_path(path, base):
    path = Path(path)
    if not path.is_absolute():
        path = Path(base) / path
    return normalize_path(path)


def split_compile_command(command_text):
    return shlex.split(command_text, posix=True)


def entry_compile_command(entry):
    if "arguments" in entry:
        return [str(argument) for argument in entry["arguments"]]
    return split_compile_command(entry.get("command", ""))


def strip_compiler_wrappers(command):
    command = list(command)
    while command and Path(command[0]).name in COMPILER_WRAPPERS:
        command.pop(0)
    return command


def object_output(compile_command):
    for index, argument in enumerate(compile_command):
        if argument == "-o" and index + 1 < len(compile_command):
            return compile_command[index + 1]
        if argument.startswith("-o") and len(argument) > 2:
            return argument[2:]
    return "unknown.obj"


def analyzer_command(compile_command, output):
    arguments = [compile_command[0]]
    index = 1
    while index < len(compile_command):
        argument = compile_command[index]
        if argument in VALUE_OUTPUT_FLAGS:
            index += 2
            continue
        if any(argument.startswith(flag) and len(argument) > len(flag)
               for flag in JOINED_VALUE_OUTPUT_FLAGS):
            index += 1
            continue
        if argument in DROP_FLAGS:
            index += 1
            continue
        arguments.append(argument)
        index += 1
    arguments.extend([
        "--analyze",
        "-Xanalyzer",
        "-analyzer-output=sarif",
        "-o",
        str(output),
    ])
    return arguments


def safe_report_paths(report_dir, object_name, base_dir):
    object_name = object_name.replace("\\", "/")
    if os.path.isabs(object_name):
        try:
            object_name = os.path.relpath(object_name, base_dir)
        except ValueError:
            object_name = object_name.lstrip("/")
    parts = []
    for part in PurePosixPath(object_name).parts:
        if part in ("", ".", "/"):
            continue
        if part == "..":
            part = "__parent__"
        parts.append(part.replace(":", "_"))
    if not parts:
        parts = ["unknown.obj"]
    base = report_dir.joinpath("objects", *parts)
    return (
        base.with_name(base.name + ".sarif"),
        base.with_name(base.name + ".log"),
        base.with_name(base.name + ".status.json"),
    )


def write_json_atomic(path, value):
    temporary = path.with_name(path.name + "." + str(os.getpid()) + ".tmp")
    temporary.write_text(json.dumps(value, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    os.replace(temporary, path)


def read_json(path):
    with path.open("r", encoding="utf-8") as input_file:
        return json.load(input_file)


def read_compile_commands_file(path):
    data = read_json(path)
    if not isinstance(data, list):
        raise ValueError(f"{path} is not a compilation database")
    return data


def ninja_compdb(build_dir):
    try:
        completed = subprocess.run(
            ["ninja", "-C", str(build_dir), "-t", "compdb"],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
    except OSError as exception:
        raise ValueError(f"cannot run ninja compdb: {exception}") from exception
    if completed.returncode != 0:
        raise ValueError(f"ninja compdb failed: {completed.stderr.strip()}")
    try:
        data = json.loads(completed.stdout)
    except json.JSONDecodeError as exception:
        raise ValueError(f"ninja compdb did not produce valid JSON: {exception}") from exception
    if not isinstance(data, list):
        raise ValueError("ninja compdb did not produce a compilation database")
    return data


def load_compilation_database(build_dir, compile_commands):
    if compile_commands:
        path = Path(compile_commands)
        return read_compile_commands_file(path), str(path)
    default_path = build_dir / "compile_commands.json"
    if default_path.exists():
        return read_compile_commands_file(default_path), str(default_path)
    if (build_dir / "build.ninja").exists():
        return ninja_compdb(build_dir), "ninja -t compdb"
    raise ValueError(
        f"no compile_commands.json in {build_dir} and no build.ninja for ninja -t compdb; "
        "configure with -DCMAKE_EXPORT_COMPILE_COMMANDS=ON or use --compile-commands")


def prepare_entries(raw_entries, build_dir):
    entries = []
    invalid = 0
    duplicates = 0
    seen_objects = set()
    for index, raw_entry in enumerate(raw_entries):
        if not isinstance(raw_entry, dict):
            invalid += 1
            continue
        try:
            command = strip_compiler_wrappers(entry_compile_command(raw_entry))
        except ValueError:
            invalid += 1
            continue
        source = raw_entry.get("file")
        if not command or not source:
            invalid += 1
            continue
        directory = absolute_path(raw_entry.get("directory") or build_dir, build_dir)
        source_path = absolute_path(source, directory)
        output = str(raw_entry.get("output") or object_output(command))
        output_path = absolute_path(output, directory)
        output_key = os.path.normcase(str(output_path))
        if output_key in seen_objects:
            duplicates += 1
            continue
        seen_objects.add(output_key)
        entries.append({
            "index": index,
            "directory": directory,
            "source": str(source),
            "source_path": source_path,
            "output": output,
            "output_path": output_path,
            "command": command,
        })
    return entries, invalid, duplicates


def normalize_root(root, source_root):
    return absolute_path(root, source_root)


def path_in_root(path, root):
    try:
        path.relative_to(root)
        return True
    except ValueError:
        return False


def target_from_object(object_name):
    match = re.search(r"(?:^|/)CMakeFiles/([^/]+)\.dir/", object_name.replace("\\", "/"))
    if match:
        return match.group(1)
    return "unknown"


def entry_matches(entry, include_roots, exclude_roots, targets, source_filters):
    source_path = entry["source_path"]
    if include_roots and not any(path_in_root(source_path, root) for root in include_roots):
        return False
    if exclude_roots and any(path_in_root(source_path, root) for root in exclude_roots):
        return False
    if targets:
        target = target_from_object(entry["output"].replace("\\", "/"))
        if target not in targets:
            return False
    if source_filters:
        source_text = str(source_path).replace("\\", "/")
        object_text = entry["output"].replace("\\", "/")
        if not any(filter_text in source_text or filter_text in object_text
                   for filter_text in source_filters):
            return False
    return True


def clean_report_outputs(report_dir):
    for directory_name in ("objects", "targets"):
        directory = report_dir / directory_name
        if directory.exists():
            shutil.rmtree(directory)
    for file_name in ("clang-csa.sarif", "summary.json", "summary.txt", "run.json"):
        try:
            (report_dir / file_name).unlink()
        except FileNotFoundError:
            pass


def terminate_process_tree(process):
    try:
        os.killpg(process.pid, signal.SIGKILL)
    except (AttributeError, OSError):
        process.kill()


def analyze_entry(entry, report_dir, timeout):
    sarif_path, log_path, status_path = safe_report_paths(
        report_dir, entry["output"], entry["directory"])
    sarif_path.parent.mkdir(parents=True, exist_ok=True)
    command = analyzer_command(entry["command"], sarif_path)
    started = time.monotonic()
    returncode = None
    timed_out = False
    error = ""
    try:
        with log_path.open("wb") as log_file:
            try:
                process = subprocess.Popen(
                    command,
                    cwd=entry["directory"],
                    stdout=log_file,
                    stderr=subprocess.STDOUT,
                    start_new_session=True,
                )
            except OSError as exception:
                error = str(exception)
                log_file.write(("clang-csa: " + error + "\n").encode("utf-8", "replace"))
            else:
                try:
                    returncode = process.wait(timeout=timeout if timeout > 0 else None)
                except subprocess.TimeoutExpired:
                    timed_out = True
                    terminate_process_tree(process)
                    process.wait()
                    log_file.write(b"clang-csa: analyzer timed out\n")
    except OSError as exception:
        error = str(exception)

    status = {
        "schema_version": 1,
        "source": entry["source"],
        "object": entry["output"],
        "sarif": sarif_path.relative_to(report_dir).as_posix(),
        "log": log_path.relative_to(report_dir).as_posix(),
        "returncode": returncode,
        "timed_out": timed_out,
        "error": error,
        "seconds": round(time.monotonic() - started, 3),
        "command": command,
    }
    try:
        write_json_atomic(status_path, status)
    except OSError as exception:
        print(f"clang-csa: cannot write analyzer status for {entry['output']}: {exception}", file=sys.stderr)
    return status


def append_count(mapping, key, amount=1):
    mapping[key] = mapping.get(key, 0) + amount


def summarize(report_dir):
    objects_dir = report_dir / "objects"
    status_paths = sorted(objects_dir.rglob("*.status.json")) if objects_dir.exists() else []
    by_checker = {}
    by_target = {}
    failures = []
    merged_runs = []
    runs_by_target = {}
    translation_units = 0
    analyzer_failures = 0
    findings = 0
    files_with_findings = 0
    invalid_statuses = []

    for status_path in status_paths:
        try:
            status = read_json(status_path)
        except (OSError, json.JSONDecodeError) as error:
            invalid_statuses.append({"status": status_path.as_posix(), "error": str(error)})
            continue
        translation_units += 1
        object_name = status.get("object", "unknown.obj")
        target = target_from_object(object_name)
        target_summary = by_target.setdefault(target, {
            "translation_units": 0,
            "files_with_findings": 0,
            "findings": 0,
            "analyzer_failures": 0,
        })
        target_summary["translation_units"] += 1

        failed = status.get("timed_out") or status.get("error") or status.get("returncode") not in (0, None)
        if failed:
            analyzer_failures += 1
            target_summary["analyzer_failures"] += 1
            failures.append({
                "object": object_name,
                "source": status.get("source", ""),
                "returncode": status.get("returncode"),
                "timed_out": bool(status.get("timed_out")),
                "error": status.get("error", ""),
                "log": status.get("log", ""),
            })

        sarif_name = status.get("sarif")
        if not sarif_name:
            continue
        sarif_path = report_dir / sarif_name
        try:
            sarif = read_json(sarif_path)
        except (OSError, json.JSONDecodeError):
            continue
        result_count = 0
        for run in sarif.get("runs", []):
            results = run.get("results") or []
            runs_by_target.setdefault(target, []).append(run)
            if results:
                merged_runs.append(run)
            result_count += len(results)
            for result in results:
                append_count(by_checker, result.get("ruleId") or "unknown")
        if result_count:
            files_with_findings += 1
            target_summary["files_with_findings"] += 1
            target_summary["findings"] += result_count
            findings += result_count

    target_reports_dir = report_dir / "targets"
    if target_reports_dir.exists():
        shutil.rmtree(target_reports_dir)
    target_reports_dir.mkdir(parents=True)
    for target, runs in sorted(runs_by_target.items()):
        safe_target = re.sub(r"[^A-Za-z0-9_.+-]", "_", target)
        target_report = {"version": "2.1.0", "runs": runs}
        target_report_name = safe_target + ".sarif"
        write_json_atomic(target_reports_dir / target_report_name, target_report)
        by_target[target]["report"] = f"targets/{target_report_name}"

    merged = {
        "$schema": "https://docs.oasis-open.org/sarif/sarif/v2.1.0/cos02/schemas/sarif-schema-2.1.0.json",
        "version": "2.1.0",
        "runs": merged_runs,
    }
    report_dir.mkdir(parents=True, exist_ok=True)
    write_json_atomic(report_dir / "clang-csa.sarif", merged)

    summary = {
        "schema_version": 1,
        "translation_units": translation_units,
        "analysis_failures": analyzer_failures,
        "findings": findings,
        "files_with_findings": files_with_findings,
        "by_checker": dict(sorted(by_checker.items(), key=lambda item: (-item[1], item[0]))),
        "by_target": dict(sorted(by_target.items())),
        "failures": failures,
        "invalid_statuses": invalid_statuses,
    }
    write_json_atomic(report_dir / "summary.json", summary)

    lines = [
        "Clang static analyzer summary",
        f"Report directory: {report_dir}",
        f"Translation units: {translation_units}",
        f"Analysis failures: {analyzer_failures}",
        f"Findings: {findings} in {files_with_findings} translation units",
        "",
        "Checkers:",
    ]
    if by_checker:
        for checker, count in sorted(by_checker.items(), key=lambda item: (-item[1], item[0])):
            lines.append(f"  {count:5d}  {checker}")
    else:
        lines.append("  none")
    lines.extend(["", "Targets:"])
    if by_target:
        for target, target_summary in sorted(by_target.items()):
            lines.append(
                f"  {target}: {target_summary['findings']} findings, "
                f"{target_summary['translation_units']} translation units, "
                f"{target_summary['analyzer_failures']} analysis failures"
            )
    else:
        lines.append("  none")
    (report_dir / "summary.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    return summary


def source_root_default():
    return normalize_path(Path(__file__).resolve().parents[2])


def run_analysis(arguments):
    build_dir = absolute_path(arguments.build_dir, Path.cwd())
    source_root = absolute_path(arguments.source_root, Path.cwd())
    report_dir = absolute_path(arguments.report_dir, build_dir)
    include_roots = [normalize_root(root, source_root) for root in arguments.include_root or []]
    exclude_roots = [normalize_root(root, source_root) for root in arguments.exclude_root or []]

    try:
        raw_entries, database_description = load_compilation_database(build_dir, arguments.compile_commands)
    except (OSError, ValueError, json.JSONDecodeError) as error:
        print(f"clang-csa: {error}", file=sys.stderr)
        return 2

    entries, invalid_entries, duplicate_entries = prepare_entries(raw_entries, build_dir)
    selected = [
        entry for entry in entries
        if entry_matches(
            entry,
            include_roots,
            exclude_roots,
            set(arguments.target or []),
            arguments.source or [],
        )
    ]
    if not selected:
        print("clang-csa: no compilation database entries match the requested scope", file=sys.stderr)
        return 2

    report_dir.mkdir(parents=True, exist_ok=True)
    clean_report_outputs(report_dir)
    manifest = {
        "schema_version": 1,
        "build_dir": str(build_dir),
        "source_root": str(source_root),
        "report_dir": str(report_dir),
        "compilation_database": database_description,
        "database_entries": len(raw_entries),
        "prepared_entries": len(entries),
        "invalid_entries": invalid_entries,
        "duplicate_entries": duplicate_entries,
        "selected_entries": len(selected),
        "include_roots": [str(root) for root in include_roots],
        "exclude_roots": [str(root) for root in exclude_roots],
        "targets": sorted(set(arguments.target or [])),
        "source_filters": arguments.source or [],
        "jobs": arguments.jobs,
        "timeout": arguments.timeout,
    }
    write_json_atomic(report_dir / "run.json", manifest)

    print(
        f"clang-csa: analyzing {len(selected)} translation units "
        f"from {database_description} with {arguments.jobs} job(s)",
        flush=True)
    completed = 0
    statuses = []
    with ThreadPoolExecutor(max_workers=arguments.jobs) as executor:
        futures = [
            executor.submit(analyze_entry, entry, report_dir, arguments.timeout)
            for entry in selected
        ]
        for future in as_completed(futures):
            statuses.append(future.result())
            completed += 1
            if completed == len(futures) or completed % 25 == 0:
                print(f"clang-csa: {completed}/{len(futures)} translation units", flush=True)

    summary = summarize(report_dir)
    print(
        f"clang-csa: {summary['findings']} findings in {summary['translation_units']} translation units; "
        f"{summary['analysis_failures']} analysis failures; reports in {report_dir}",
        flush=True)
    return 0


def add_run_parser(subparsers):
    parser = subparsers.add_parser("run", help="analyze compilation database entries")
    parser.add_argument("--build-dir", required=True, help="build directory containing compile_commands.json or build.ninja")
    parser.add_argument("--compile-commands", help="explicit compilation database path")
    parser.add_argument("--source-root", default=str(source_root_default()), help="source tree root for scope filters")
    parser.add_argument("--report-dir", default="clang-csa", help="report directory; relative paths are inside the build directory")
    parser.add_argument("--include-root", action="append", help="source root to include; repeatable, empty means the whole tree")
    parser.add_argument("--exclude-root", action="append", help="source root to exclude; repeatable")
    parser.add_argument("--target", action="append", help="exact CMake target name to include; repeatable")
    parser.add_argument("--source", action="append", help="source or object path substring to include; repeatable")
    parser.add_argument("--jobs", type=int, default=4, help="parallel analyzer jobs")
    parser.add_argument("--timeout", type=float, default=120.0, help="per-translation-unit timeout in seconds; zero disables it")
    parser.set_defaults(handler=run_analysis)


def main(argv):
    parser = argparse.ArgumentParser(description="Manual Clang static analyzer driver")
    subparsers = parser.add_subparsers(dest="mode", required=True)
    add_run_parser(subparsers)
    summary_parser = subparsers.add_parser("summary", help="aggregate an existing report directory")
    summary_parser.add_argument("--report-dir", required=True)
    arguments = parser.parse_args(argv[1:])
    if arguments.mode == "summary":
        summarize(Path(arguments.report_dir))
        return 0
    if arguments.jobs < 1:
        print("clang-csa: --jobs must be at least 1", file=sys.stderr)
        return 2
    return arguments.handler(arguments)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
