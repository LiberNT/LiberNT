# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
# PURPOSE:     Run the external uACPI MAIN fixtures against the NTOS AML interpreter
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import subprocess
import sys
import tempfile


# Observations on Windows 11, which does not give the uACPI result for these fixtures either.
WINDOWS = {
    **dict.fromkeys(("bad-opcodes", "concat-res", "copy-object-opregion", "duplicate-fields-existing-name",
                     "duplicate-fields", "duplicate-named", "event", "event-reset", "index-references", "indices-1",
                     "indices-2", "read-from-deleted-field", "scope", "store-via-argx-to-namespace-objects"),
                    "gives another status or value than the case expects"),
    **dict.fromkeys(("package-reference-cycle", "reference-cycle-via-reg", "table-loading-0", "table-loading-2",
                     "table-overrides"), "rejects Load from a Buffer"),
    **dict.fromkeys(("table-loading-3", "table-loading-4", "table-loading-5"), "LoadTable does not find the DSDT"),
    **dict.fromkeys(("copy-object-self", "copy-object-to-predefined", "indices-0"), "stops with a bug check"),
    **dict.fromkeys(("hanging-while", "infinite-recursion"), "does not finish booting"),
    "copy-a-method": "copies an empty object, then returns no value",
    "global-lock-is-shared-with-firmware": "rejects DataTableRegion",
    "index-bank-fields": "reads another value from a split field",
    "reg-devices": "does not call _REG for the method-local region",
    "table-loading-1": "the first Load leaves no usable handle",
}


def execute(runner, arguments):
    result = subprocess.run([runner, *arguments], capture_output=True, text=True, errors="replace")
    if result.returncode:
        print((result.stderr or result.stdout).rstrip())
    return result.returncode == 0


def compare(args, directory):
    sys.path.insert(0, str(args.tests.resolve()))
    from run_tests import generate_test_cases, get_case_name_and_expected_result
    from utilities.asl import ASLSource

    sources = sorted((args.tests / "test-cases").glob("*.asl"))
    if not sources:
        raise SystemExit("No uACPI test sources")
    sources.extend(Path(p) for p in generate_test_cases(args.compiler, directory))
    passed = api = api_passed = failed = compile_failed = reference_failed = 0
    different = 0
    for source in sources:
        try:
            aml = ASLSource.compile(str(source.resolve()), args.compiler, directory)
            _, kind, value = get_case_name_and_expected_result(source)
        except (RuntimeError, subprocess.SubprocessError) as error:
            print(f"COMPILE FAILED {source.name}\n{error}")
            compile_failed += 1
            continue
        arguments = [aml, "--expect", kind, value]
        if args.reference and not execute(args.reference, arguments):
            print(f"REFERENCE FAILED {source.name}")
            reference_failed += 1
        if kind == "str" and value.startswith("check-"):
            api += 1
            if not args.api_runner:
                print(f"API {source.name} requires acpi_uacpi ({value})")
            elif execute(args.api_runner, arguments):
                print(f"PASS {source.name}")
                api_passed += 1
            else:
                print(f"FAIL {source.name} expected {value}")
        elif execute(args.runner, arguments):
            known = WINDOWS.get(source.stem)
            print(f"PASS {source.name}" + (f" (Windows 11 {known})" if known else ""))
            different += bool(known)
            passed += 1
        else:
            print(f"FAIL {source.name} expected {kind} {value}")
            failed += 1
    print(f"LiberNT MAIN {passed}/{passed + failed} passed, {failed} failed, "
          f"{api} uACPI API cases, {compile_failed} compile failures")
    if args.api_runner:
        print(f"LiberNT API {api_passed}/{api} passed")
    print(f"{different} passed cases differ from Windows 11")
    if args.reference:
        print(f"uACPI {len(sources) - compile_failed - reference_failed}/{len(sources)} passed")
    return int(bool(failed or (args.api_runner and api_passed != api) or compile_failed or reference_failed or not passed))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Use a trusted external uACPI checkout and its test generators")
    parser.add_argument("tests", type=Path, help="uACPI tests directory")
    parser.add_argument("runner", type=Path, help="built acpi_aml")
    parser.add_argument("--api-runner", type=Path, help="built acpi_uacpi, for the cases that use the uACPI C interface")
    parser.add_argument("--compiler", default="iasl")
    parser.add_argument("--reference", type=Path, help="also run uACPI's test-runner on identical AML")
    with tempfile.TemporaryDirectory() as work:
        raise SystemExit(compare(parser.parse_args(), work))
