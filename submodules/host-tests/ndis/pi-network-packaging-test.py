# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Exercise default Pi network-driver selection in generic builds
# COPYRIGHT:   Copyright 2026 LiberNT contributors

import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", required=True)
parser.add_argument("--cmake", required=True)
args = parser.parse_args()
root = pathlib.Path(args.root).resolve()
fixture = r'''
cmake_minimum_required(VERSION 3.16)
project(network_selection NONE)
set(REACTOS_SOURCE_DIR "${SOURCE_ROOT}")
set(REACTOS_TARGET_NT 0xA00)
if(ARCH STREQUAL "amd64" OR ARCH STREQUAL "arm64")
    set(ARCH_64BIT TRUE)
endif()
function(add_subdirectory directory)
    get_filename_component(name "${directory}" NAME)
    file(APPEND "${CMAKE_BINARY_DIR}/selected.txt" "${name}\n")
endfunction()
file(WRITE "${CMAKE_BINARY_DIR}/selected.txt" "")
include("${SOURCE_ROOT}/drivers/network/dd/CMakeLists.txt")
'''
with tempfile.TemporaryDirectory() as temporary:
    directory = pathlib.Path(temporary)
    (directory / "CMakeLists.txt").write_text(fixture)
    for architecture in ("arm64", "arm", "amd64", "i386"):
        build = directory / architecture
        subprocess.run(
            [args.cmake, "-S", str(directory), "-B", str(build),
             "-DSOURCE_ROOT=" + str(root), "-DARCH=" + architecture],
            check=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        )
        selected = set((build / "selected.txt").read_text().splitlines())
        expected = set()
        if architecture in ("arm64", "amd64"):
            expected.add("bcmgenet")
        if architecture in ("arm64", "arm"):
            expected.update(("cyw43455", "cyw43455sdio"))
        actual = selected & {"bcmgenet", "cyw43455", "cyw43455sdio"}
        assert actual == expected, (architecture, actual, expected)
print("Generic builds select Pi network drivers only on supported targets")
