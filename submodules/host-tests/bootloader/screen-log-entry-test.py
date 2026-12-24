# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Verify which generated BCD stores carry the screen-only boot entry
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


def menu_entries(path):
    objects = read_objects(path)
    manager = objects["{9dea862c-5cdd-4e70-acc1-f32b344d4795}"]
    return [objects[entry]["12000004"][0] for entry in manager["24000001"]]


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
            'function(add_cd_file)\nendfunction()\n'
            'foreach(_target bootmgfw winload native-wimage)\n'
            '    add_executable(${_target} IMPORTED GLOBAL)\n'
            '    set_property(TARGET ${_target} PROPERTY IMPORTED_LOCATION "${CMAKE_COMMAND}")\n'
            'endforeach()\n'
            'add_custom_target(livecd_files)\n'
            'add_custom_target(livecd_hives)\n'
            'set_property(GLOBAL PROPERTY LIBERNT_STANDARD_SIGNATURE 4C4E5431)\n'
            'set_property(GLOBAL PROPERTY LIBERNT_STANDARD_SYSTEM_START 2048)\n'
            f'add_subdirectory("{args.root.as_posix()}/image/bcd" bcd)\n'
        )
        for arch, debug, entry in (("arm64", "ON", None), ("amd64", "ON", None),
                                   ("i386", "ON", None), ("arm64", "OFF", None),
                                   ("arm64", "ON", "ON"), ("arm64", "OFF", "ON")):
            build = source / f"{arch}-{debug}-{entry}"
            options = [f"-DBOOTLOADER_SCREEN_LOG_ENTRY={entry}"] if entry else []
            result = subprocess.run(
                [args.cmake, "-S", str(source), "-B", str(build),
                 f"-DARCH={arch}", f"-DDBG={debug}",
                 "-DBOOTLOADER_KERNEL_DEBUG=ON", "-DBOOTLOADER_DEBUG_PORT=NET", *options],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                text=True,
            )
            if result.returncode:
                print(result.stdout, end="")
                result.check_returncode()
            stores = {store.parent.relative_to(build).as_posix(): store
                      for store in (build / "bcd").rglob("bcd.inf")}
            assert stores.keys() == {"bcd", "bcd/media", "bcd/mediawim", "bcd/standard", "bcd/template"}, stores
            for name, store in stores.items():
                if entry and name in ("bcd", "bcd/standard"):
                    check_store(store)
                else:
                    assert menu_entries(store) == ["LiberNT"], (arch, debug, name, menu_entries(store))
        for debug, enabled, port, expected in (("ON", "ON", "FILE", "FILE"),
                                               ("ON", "OFF", "FILE", None),
                                               ("ON", "ON", "FILE,NET", "FILE"),
                                               ("ON", "ON", "NET,FILE:lastboot.log", "FILE:lastboot.log"),
                                               ("ON", "ON", "NET", None),
                                               ("OFF", "ON", "FILE", None)):
            subprocess.run([args.cmake, "-S", str(source), "-B", str(build),
                            "-DARCH=amd64", f"-DDBG={debug}", f"-DBOOTLOADER_KERNEL_DEBUG={enabled}",
                            f"-DBOOTLOADER_DEBUG_PORT={port}"], check=True, stdout=subprocess.DEVNULL)
            template = read_objects(build / "bcd/template/bcd.inf")
            manager = template["{9dea862c-5cdd-4e70-acc1-f32b344d4795}"]
            entry = template[manager["23000003"][0]]
            assert entry["260000a0"] == (["01"] if expected else ["00"]), (debug, enabled, port)
            ports = [v for v in entry["12000030"][0].split() if v.startswith("DEBUGPORT=")]
            assert ports == ([f"DEBUGPORT={expected}"] if expected else []), ports
            assert manager["16000010"] == ["00"]
    print("Only the disk image stores of a build that asks for the screen-only entry have it")


if __name__ == "__main__":
    main()
