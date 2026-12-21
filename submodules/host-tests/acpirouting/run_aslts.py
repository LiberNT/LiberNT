# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Compare selected 64-bit ASLTS methods with ACPICA on identical AML
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import re
import subprocess
import tempfile


GROUPS = (
    (["arithmetic/arithmetic"], "ADD0 SUB0 MTP0 DVD0 ICR0 DCR0 AND0 NAN0 NOR0 NOT0 OR00 XOR0 MOD0 SHL0 SHR0 FSL0 FSR0"),
    (["logic/logical"], "LAN0 LN00 LOR0 LEQ0 LGR0 LGE0 LL00 LLE0 LNE0"),
    (["manipulation/mid"], "MID0"),
    (["manipulation/" + name for name in ("store", "tointeger", "todecimalstring", "tohexstring",
                                         "touuid", "eisaid", "unicode", "tofrombcd")],
     "TOI0 TOD0 TOH0 TOU0 EIS0 UNI0 BCD1 BCD2"),
    (["manipulation/" + name for name in ("store", "tostring", "tobuffer", "sizeof")],
     "TOB0 TOS0 SZO0"),
)

BUFFER_CHECKS = {
    "TOB0/integer": 'M302 ("TOB0", 9, "p322", P322, P323, One)',
    "TOB0/dynamic": 'M322 ("TOB0")',
    "TOB0/buffer": 'M302 ("TOB0", 6, "p325", P325, P325, One)',
}


def compile_group(runtime, sources, methods, work):
    common = (runtime / "cntl/common.asl").read_text()
    constants = [line for line in common.splitlines() if re.search(r"Name \((BIG0|C00[0-7]),", line)]
    lines = ['DefinitionBlock ("", "DSDT", 2, "LBRNT", "ASLTEST", 1)', '{',
             'Name (F64, One)', 'Name (Y602, Zero)', 'Name (ECNT, Zero)',
             'Method (ERR, 7) { Increment (ECNT) }',
             'Method (CH03, 5) { Increment (ECNT) }', 'Method (CH04, 7) { Increment (ECNT) }',
             'Method (M4C0, 4) { Increment (ECNT) }', 'Method (SRMT, 1) {}', *constants]
    for source in sources:
        path = runtime / "collections/functional" / (source + ".asl")
        lines.append(f'Include ("{path.as_posix()}")')
    for index, method in enumerate(methods):
        call = BUFFER_CHECKS.get(method, f"{method} ()")
        lines.append(f'Method (T{index:03}, 0) {{ ECNT = Zero {call} Return (ECNT) }}')
    (work / "test.asl").write_text("\n".join(lines + ["}", ""]))
    result = subprocess.run(["iasl", "-oa", "test.asl"], cwd=work, text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.returncode:
        raise SystemExit(result.stdout)


def compare(runtime, runner):
    passed = shared = different = 0
    isolated = 0
    for sources, names in GROUPS:
        methods = names.split()
        if "TOB0" in methods:
            methods.extend(BUFFER_CHECKS)
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            compile_group(runtime, sources, methods, work)
            commands = ";".join(f"execute T{i:03}" for i in range(len(methods)))
            log = subprocess.check_output(["acpiexec", "-b", commands, "test.aml"], cwd=work,
                                          stderr=subprocess.STDOUT, text=True)
            for index, method in enumerate(methods):
                entry = f"T{index:03}"
                values = re.findall(rf"Evaluation of \\{entry} returned object[^\n]*\n\s*\[Integer\] = (\w+)", log)
                if len(values) != 1:
                    raise SystemExit(f"Missing ACPICA result for {method}\n{log}")
                reference = int(values[0], 16)
                local = subprocess.run([runner, "test.aml", entry], cwd=work, text=True, capture_output=True)
                match = re.fullmatch(rf"{entry} = (\d+)\s*", local.stdout)
                actual = int(match[1]) if match and not local.returncode else None
                print(f"{method}   ACPICA errors {reference}   LiberNT errors {actual if actual is not None else 'unavailable'}")
                if local.stderr:
                    print(local.stderr.rstrip())
                if method in BUFFER_CHECKS:
                    isolated += actual == reference == 0
                elif actual != reference:
                    different += 1
                elif reference:
                    shared += 1
                else:
                    passed += 1
            for line in log.splitlines():
                if "ACPI Error:" in line:
                    print(line)
    print(f"{passed} passed, {shared} failed on both, {different} differed or could not run")
    print(f"{isolated}/{len(BUFFER_CHECKS)} isolated ToBuffer checks passed on both")
    return 1 if shared or different or isolated != len(BUFFER_CHECKS) else 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Run selected external ASLTS methods with iasl, acpiexec and acpi_aml")
    parser.add_argument("aslts", type=Path, help="ACPICA tests/aslts directory")
    parser.add_argument("runner", type=Path, help="built host-tests/acpirouting/acpi_aml")
    args = parser.parse_args()
    raise SystemExit(compare(args.aslts.resolve() / "src/runtime", args.runner.resolve()))
