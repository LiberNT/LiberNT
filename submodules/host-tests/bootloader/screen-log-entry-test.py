# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Verify generated screen-only BCD entries without debugger transports
# COPYRIGHT:   Copyright 2026 LiberNT contributors

import argparse
import csv
import re
import subprocess
import tempfile
from pathlib import Path


def read_objects(path):
    objects = {}
    for line in path.read_text().splitlines():
        if not line.startswith("BCD,"):
            continue
        fields = next(csv.reader([line]))
        match = re.search(r"\\Objects\\(\{[^}]+\})\\Elements\\([0-9a-f]+)$",
                          fields[1], re.IGNORECASE)
        if match:
            objects.setdefault(match[1], {})[match[2].lower()] = fields[4:]
    return objects


def check_store(path):
    objects = read_objects(path)
    normal = [key for key, value in objects.items()
              if value.get("12000004") == ["LiberNT"]]
    screen = [key for key, value in objects.items()
              if value.get("12000004") == ["LiberNT (screen boot log)"]]
    assert len(normal) == 1, normal
    assert len(screen) == 1, "Missing independent screen boot-log entry"
    original, diagnostic = objects[normal[0]], objects[screen[0]]
    for element in ("11000001", "12000002", "21000001",
                    "22000002", "22000011", "22000012"):
        assert diagnostic[element] == original[element], element
    assert "14000006" not in diagnostic, "Debugger settings must not be inherited"
    assert diagnostic["260000a0"] == ["01"]
    assert diagnostic["26000091"] == ["01"]
    options = diagnostic["12000030"][0].upper().split()
    assert [item for item in options if item.startswith("DEBUGPORT=")] == [
        "DEBUGPORT=SCREEN"
    ], options
    assert not {"NODEBUG", "CRASHDEBUG", "BREAK"} & set(options), options
    assert "DEBUGPORT=NET" in original["12000030"][0], original
    manager = objects["{9dea862c-5cdd-4e70-acc1-f32b344d4795}"]
    assert manager["23000003"] == normal, "Normal boot default changed"
    assert manager["24000001"] == normal + screen


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--cmake", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        source = Path(directory)
        (source / "CMakeLists.txt").write_text(
            'cmake_minimum_required(VERSION 3.16)\n'
            'project(screen_boot_log NONE)\n'
            f'set(REACTOS_SOURCE_DIR "{args.root.as_posix()}")\n'
            'set(REACTOS_BINARY_DIR "${CMAKE_BINARY_DIR}")\n'
            'add_executable(bootmgfw IMPORTED GLOBAL)\n'
            'set_property(TARGET bootmgfw PROPERTY IMPORTED_LOCATION "${CMAKE_COMMAND}")\n'
            f'add_subdirectory("{args.root.as_posix()}/image/bcd" bcd)\n'
        )
        for arch, debug in (("arm64", "ON"), ("amd64", "ON"),
                            ("i386", "ON"), ("arm64", "OFF")):
            build = source / f"{arch}-{debug}"
            result = subprocess.run(
                [args.cmake, "-S", str(source), "-B", str(build),
                 f"-DARCH={arch}", f"-DDBG={debug}",
                 "-DBOOTLOADER_KERNEL_DEBUG=ON", "-DBOOTLOADER_DEBUG_PORT=NET"],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                text=True,
            )
            if result.returncode:
                print(result.stdout, end="")
                result.check_returncode()
            check_store(build / "bcd" / "bcd.inf")
    print("Screen-only BCD entry preserves normal boot on all tested targets")


if __name__ == "__main__":
    main()
