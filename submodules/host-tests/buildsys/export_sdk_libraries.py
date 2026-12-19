# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
# PURPOSE:     Check incremental SDK library exports after removing the export directory
# COPYRIGHT:   Copyright 2026 LiberNT

from pathlib import Path
import subprocess
import sys
import tempfile


cmake, ninja, archiver, macros = sys.argv[1:]
with tempfile.TemporaryDirectory() as work:
    root = Path(work)
    build = root / "build"
    export = build / "sdk"
    archive = export / "probe.a"
    (root / "probe.c").write_text("int probe(void) { return 42; }\n")
    (root / "CMakeLists.txt").write_text("""\
cmake_minimum_required(VERSION 3.16)
project(ExportTest C)
include("${MACROS}")
add_library(probe STATIC probe.c)
set_target_properties(probe PROPERTIES PREFIX "" SUFFIX ".a")
export_sdk_libraries(export_probe "${CMAKE_BINARY_DIR}/sdk" LIBRARIES probe)
""")
    subprocess.run([cmake, "-S", root, "-B", build, "-G", "Ninja", f"-DCMAKE_MAKE_PROGRAM={ninja}",
                    f"-DCMAKE_AR={archiver}", f"-DMACROS={macros}"], check=True)
    command = [ninja, "-C", build, "export_probe"]
    subprocess.run(command, check=True)
    contents = archive.read_bytes()
    members = subprocess.check_output([archiver, "t", archive]).splitlines()
    if len(members) != 1:
        sys.exit("Expected one object in the exported library")

    log = build / ".ninja_log"
    initial = log.read_bytes()
    subprocess.run(command, check=True)
    if log.read_bytes() != initial:
        sys.exit("The unchanged export ran build commands")

    export.rename(build / "previous")
    subprocess.run(command, check=True)
    if not archive.is_file() or archive.read_bytes() != contents:
        sys.exit("The SDK library was not restored with its original contents")
