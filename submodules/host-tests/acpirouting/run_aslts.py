# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Compare selected 64-bit ASLTS methods with ACPICA on identical AML
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import subprocess
import tempfile


GROUPS = (
    (["manipulation/match1"], "MAT0"),
    (["control/ctl0", "control/ctl1", "control/ctl2"], "CTL0 CTL1 CTL2"),
    (["control/while"], "WHL0"),
    (["control/switch1", "control/switch2", "control/switch3"], "SW01 SW02 SW03 SW04 SW05 SW06 SW07"),
    (["local/local"], "CMO0"),
    (["arithmetic/arithmetic"], "ADD0 SUB0 MTP0 DVD0 ICR0 DCR0 AND0 NAN0 NOR0 NOT0 OR00 XOR0 MOD0 SHL0 SHR0 FSL0 FSR0"),
    (["logic/logical"], "LAN0 LN00 LOR0 LEQ0 LGR0 LGE0 LL00 LLE0 LNE0"),
    (["manipulation/mid"], "MID0"),
    (["manipulation/" + name for name in ("store", "tointeger", "todecimalstring", "tohexstring",
                                         "touuid", "eisaid", "unicode", "tofrombcd")],
     "TOI0 TOD0 TOH0 TOU0 EIS0 UNI0 BCD1 BCD2"),
    (["manipulation/" + name for name in ("store", "tostring", "tobuffer", "sizeof", "concatenate")],
     "TOB0 TOS0 SZO0 CCT0"),
)

BUFFER_CHECKS = {
    "TOB0/integer": 'M302 ("TOB0", 9, "p322", P322, P323, One)',
    "TOB0/dynamic": 'M322 ("TOB0")',
    "TOB0/buffer": 'M302 ("TOB0", 6, "p325", P325, P325, One)',
}

INTEGER_INPUTS = {
    "TOI0/P308": "ToInteger (DerefOf (P308 [11]))",
    "TOI0/P310": "ToInteger (DerefOf (P310 [11]))",
}


def compile_group(runtime, sources, methods, work, compiler, ssdt=False):
    common = (runtime / "cntl/common.asl").read_text()
    exceptions = (runtime / "cntl/ehandle.asl").read_text()
    constants = [line for line in common.splitlines()
                 if re.search(r"Name \((BIG0|ALL0|C00[0-7]|C016|Z062|FNAM),", line)]
    constants.extend(line for line in exceptions.splitlines()
                     if re.search(r"Name \((Z063|EXC0|EX00|EX01|EX04|EX05),", line))
    for file, names in [(common, ("RNG0", "M4C0", "MBS0", "SFT1", "SETF", "THDR")), (exceptions, ("CH03", "CH04", "ST16"))]:
        for name in names:
            helper = re.search(rf"^    Method \({name},.*?^    }}", file, re.MULTILINE | re.DOTALL)
            if not helper:
                raise SystemExit(f"Missing ASLTS helper {name}")
            constants.append(helper[0])
    table = re.search(r"^    Name \(PF00,.*?^    }\)", exceptions, re.MULTILINE | re.DOTALL)
    if not table:
        raise SystemExit("Missing ASLTS exception table")
    constants.append(table[0])
    signature = "SSDT" if ssdt else "DSDT"
    lines = [f'DefinitionBlock ("", "{signature}", 2, "LBRNT", "ASLTEST", 1)', '{']
    if ssdt:
        lines.extend([r'External (\_SB.PCI0, DeviceObj)', r'Scope (\_SB.PCI0)', '{',
                      'Name (LBTS, "LiberNT ASL test")'])
    lines.extend(['Name (F64, One)', 'Name (ISZC, 16)', 'Name (Y602, Zero)', 'Name (ERRS, Zero)',
                  'Method (ERR, 7) { Increment (ERRS) }', 'Method (SRMT, 1) {}', *constants])
    for source in sources:
        path = runtime / "collections/functional" / (source + ".asl")
        lines.append(f'Include ("{path.as_posix()}")')
    for index, method in enumerate(methods):
        if method in INTEGER_INPUTS:
            lines.append(f'Method (T{index:03}, 0) {{ Return ({INTEGER_INPUTS[method]}) }}')
            continue
        call = BUFFER_CHECKS.get(method, f"{method} ()")
        lines.append(f'Method (T{index:03}, 0) {{ ERRS = Zero {call} Return (ERRS) }}')
    if ssdt:
        lines.append('}')
    (work / "test.asl").write_text("\n".join(lines + ["}", ""]))
    result = subprocess.run([compiler, "-oa", "-cr", "test.asl"], cwd=work, text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.returncode:
        raise SystemExit(result.stdout)


def save_firmware_tables(base, work):
    """Write the two tables that acpiexec lists in its XSDT, as the suite itself spells them out."""
    names = []
    for source, name in (("region/dtregions.asl", "SSDT"), ("table/loadtable.asl", "OEMT")):
        text = (base / source).read_text()
        body = re.search(rf"Name \({name}, Buffer \(0x\w+\)\s*{{(.*?)}}\)", text, re.DOTALL)
        if not body:
            raise ValueError(f"No {name} table in {source}")
        text = re.sub(r"/\*.*?\*/|//[^\n]*", "", body[1], flags=re.DOTALL)
        (work / f"{name}.bin").write_bytes(bytes(int(value, 16) for value in re.findall(r"0x(\w+)", text)))
        names.append(f"{name}.bin")
    return names


def compile_collection(compiler, collection, work):
    run = (collection / "RUN.asl").read_text()
    run = re.sub(r"/\*.*?\*/|//[^\n]*", "", run, flags=re.DOTALL)
    calls = re.findall(r"^\s*([A-Z0-9_]{3,4})\s*\(\s*\)", run, re.MULTILINE)
    methods = list(dict.fromkeys(name for name in calls if name not in ("FTTT", "SKIP", "BLCK")))
    if not methods:
        raise ValueError(f"No test methods found in {collection}")
    source = (collection / "MAIN.asl").read_text()
    blocks = re.split(r"(?=^DefinitionBlock\s*\()", source, flags=re.MULTILINE)[1:]
    if not blocks:
        raise ValueError(f"No DefinitionBlock in {collection}")
    pos = blocks[0].rindex("}")
    wrappers = [f"Method (LB{i:02}, 0) {{ STRT (Zero) {method} () Return (Add (ERRS, ERR7)) }}"
                for i, method in enumerate(methods)]
    blocks[0] = blocks[0][:pos] + "\n".join(wrappers) + "\n" + blocks[0][pos:]
    makefile = collection / "Makefile"
    diagnostics = re.findall(r"-vx\s+(\d+)", makefile.read_text()) if makefile.is_file() else []
    if collection.name in ("control", "descriptor", "external", "manipulation", "module", "name", "reference", "region", "table"):
        diagnostics.append("6141")
    if collection.name == "module":
        diagnostics.append("6142")
    tables = []
    for i, block in enumerate(blocks):
        name = f"table{i}"
        (work / (name + ".asl")).write_text(block)
        expected = diagnostics if not i else (["6141"] if collection.name == "external" and i == 1 else [])
        options = [arg for number in expected for arg in ("-vx", number)]
        result = subprocess.run([compiler, "-oa", "-cr", "-ve", *options, "-I", collection,
                                 "-p", name, name + ".asl"], cwd=work, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if result.returncode:
            raise ValueError(result.stdout)
        tables.append(name + ".aml")
    save_firmware_tables(collection.parent, work)
    return methods, tables


def run_collection_method(runner, work, tables, job):
    index, method = job
    entry = f"LB{index:02}"
    options = ["-to", "120"] if method == "WHL0" else []
    output = []
    results = []
    for engine, command in (("ACPICA", ["acpiexec", *options, "-b", f"execute {entry}", *tables]),
                            ("LiberNT", [runner, "--firmware", "SSDT.bin", "--firmware", "OEMT.bin", "--method", entry, *tables])):
        try:
            run = subprocess.run(command, cwd=work, text=True, errors="replace", timeout=180 if engine == "ACPICA" else 60,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        except subprocess.TimeoutExpired:
            results.append(None)
            output.append(f"{engine} timed out")
            continue
        if engine == "ACPICA":
            matches = re.findall(rf"Evaluation of \\{entry} returned object[^\n]*\n\s*\[Integer\] = (\w+)", run.stdout)
            value = int(matches[0], 16) if len(matches) == 1 and not run.returncode else None
        else:
            match = re.fullmatch(rf"{entry} = (\d+)\s*", run.stdout)
            value = int(match[1]) if match and not run.returncode else None
        results.append(value)
        if value is None:
            output.extend(line for line in run.stdout.splitlines()
                          if "failed" in line or "AML offset" in line or "Error:" in line)
    return method, *results, output


# LiberNT error count and the reason. None means that the method gives no result. The named uACPI cases need the opposite.
CONFLICTS = {
    "CBF0": (1280, "uACPI string-and-buffer-stores-to-fields keeps the last part of a long store to a field"),
    "BFC0": (384, "uACPI string-and-buffer-stores-to-fields keeps the last part of a long store to a field"),
    "RFC0": (None, "uACPI table-loading-2 refuses a store through a reference to a local package, which M743 needs"),
    "REF9": (5289, "uACPI store-via-argx-to-namespace-objects and index-references refuse these stores"),
    "TOH0": (2, "uACPI to-x expects another ToHexString format"),
    "DCM0": (2, "uACPI to-x expects another ToHexString format"),
    "TOI0": (4, "uACPI to-integer expects other octal and long hexadecimal results"),
    "M300": (1, "M0BA expects a mutex order exception that neither ACPICA nor uACPI raises when it runs alone"),
}


def compare_functional(runtime, runner, compiler):
    explained = 0
    unexplained = []
    passed = failed = reference_passed = errors = 0
    base = runtime / "collections/functional"
    collections = sorted(main.parent for main in base.glob("*/MAIN.asl") if main.parent.name != "FULL")
    if not collections:
        raise SystemExit(f"No ASLTS functional collections in {base}")
    with ThreadPoolExecutor(max_workers=3) as pool:
        for collection in collections:
            with tempfile.TemporaryDirectory() as directory:
                work = Path(directory)
                try:
                    methods, tables = compile_collection(compiler, collection, work)
                except ValueError as exc:
                    errors += 1
                    print(f"{collection.name} compile failed\n{exc}")
                    continue
                jobs = [pool.submit(run_collection_method, runner, work, tables, job) for job in enumerate(methods)]
                for job in jobs:
                    method, reference, actual, output = job.result()
                    print(f"{collection.name}/{method}   ACPICA errors {reference}   LiberNT errors {actual}")
                    for line in output[:5]:
                        print(line)
                    reference_passed += reference == 0
                    if actual == 0:
                        passed += 1
                        continue
                    failed += 1
                    known = CONFLICTS.get(method)
                    if known and known[0] == actual:
                        explained += 1
                        print(f"Conflict: {known[1]}")
                    else:
                        unexplained.append(f"{collection.name}/{method}")
    print(f"LiberNT passed {passed} of {passed + failed}, ACPICA {reference_passed}, {errors} collections failed to compile")
    print(f"{explained} failures are known conflicts, {len(unexplained)} unexplained", *unexplained)
    return int(bool(failed or errors or not passed))


def compare_windows(runtime, runner, output, compiler):
    sources = ["manipulation/" + name for name in
               ("store", "tostring", "tobuffer", "sizeof", "todecimalstring", "tohexstring", "tointeger")]
    sources += ["constant/constants", "control/switch5", "control/switch6", "descriptor/rtemplate",
                "descriptor/interrupt", "descriptor/concatenaterestemplate", "bfield/crbuffield"]
    methods = ["TOH0", "TOB0", "TOS0", "SZO0", "TOI0", *INTEGER_INPUTS,
               "CST1", "SW09", "SW10", "DCM0", "RT18", "RT1B", "CBF0"]
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        compile_group(runtime, sources, methods, work, compiler, ssdt=True)
        table = work / "test.aml"
        if output:
            with output.open("xb") as file:
                file.write(table.read_bytes())
        return subprocess.run([runner, "aslts", table]).returncode


def compare(runtime, runner, compiler):
    passed = shared = different = 0
    isolated = 0
    for sources, names in GROUPS:
        methods = names.split()
        if "TOB0" in methods:
            methods.extend(BUFFER_CHECKS)
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            compile_group(runtime, sources, methods, work, compiler)
            commands = ";".join(f"execute T{i:03}" for i in range(len(methods)))
            options = ["-to", "120"] if "WHL0" in methods else []
            log = subprocess.check_output(["acpiexec", *options, "-b", commands, "test.aml"], cwd=work,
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
    parser.add_argument("runner", type=Path, help="built acpi_aml, or acpi_eval for --windows")
    parser.add_argument("--compiler", default="iasl", help="iasl executable for the external test sources")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--functional", action="store_true", help="compare top-level methods from all ASLTS functional collections")
    mode.add_argument("--windows", action="store_true", help="check twelve methods and two individual inputs against Windows 11 PE results")
    parser.add_argument("--save-ssdt", type=Path, help="save the --windows SSDT for IoAcpiIoctl in a new file")
    args = parser.parse_args()
    runtime = args.aslts.resolve() / "src/runtime"
    if args.windows:
        raise SystemExit(compare_windows(runtime, args.runner.resolve(), args.save_ssdt, args.compiler))
    if args.save_ssdt:
        parser.error("--save-ssdt requires --windows")
    if args.functional:
        raise SystemExit(compare_functional(runtime, args.runner.resolve(), args.compiler))
    raise SystemExit(compare(runtime, args.runner.resolve(), args.compiler))
