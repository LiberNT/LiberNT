# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Verify enabled emulators are required dependencies of OS images
# COPYRIGHT:   Copyright 2026 LiberNT contributors

import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cmake", required=True)
args = parser.parse_args()
root = args.root.resolve().as_posix()

with tempfile.TemporaryDirectory() as temporary:
    directory = Path(temporary)
    source = directory / "source"
    for dependency in ("", "External/fmt", "External/range-v3", "External/rpmalloc",
                       "External/unordered_dense", "External/xxhash/cmake_unofficial"):
        path = source / "submodules/fex-arm64ec" / dependency
        path.mkdir(parents=True, exist_ok=True)
        (path / "CMakeLists.txt").touch()
    sdk = source / "sdk/cmake"
    sdk.mkdir(parents=True)
    (sdk / "nested-build.cmake").write_text(
        (args.root / "sdk/cmake/nested-build.cmake").read_text()
    )
    (directory / "CMakeLists.txt").write_text(
        f"""
cmake_minimum_required(VERSION 3.16)
project(fex_package_test NONE)
set(REACTOS_SOURCE_DIR "{source.as_posix()}")
set(REACTOS_BINARY_DIR "${{CMAKE_BINARY_DIR}}")
set(ARCH arm64)
include("{root}/sdk/cmake/CMakeMacros.cmake")
foreach(target liberntiso livecd_files preinstall_files registry_inf submodules fex_arm64ec_sdk_libs)
    add_custom_target(${{target}})
endforeach()
function(export_sdk_libraries target)
    add_custom_target(${{target}})
endfunction()
include("{root}/submodules/fex-arm64ec.cmake")
foreach(image liberntiso livecd_files preinstall_files)
    get_target_property(dependencies ${{image}} MANUALLY_ADDED_DEPENDENCIES)
    foreach(emulator fex-arm64ec-build fex-wow64-build)
        if(NOT emulator IN_LIST dependencies)
            message(FATAL_ERROR "${{image}} does not require ${{emulator}}")
        endif()
    endforeach()
endforeach()
foreach(image LIVECD PREINSTALL)
    get_property(files GLOBAL PROPERTY ${{image}}_FILE_LIST)
    foreach(dll arm64ecfex.dll wow64fex.dll)
        if(NOT "${{files}}" MATCHES "reactos/system32/${{dll}}=")
            message(FATAL_ERROR "${{image}} does not require ${{dll}}")
        endif()
    endforeach()
endforeach()
"""
    )
    subprocess.run(
        [args.cmake, "-S", str(directory), "-B", str(directory / "build")],
        check=True,
    )
