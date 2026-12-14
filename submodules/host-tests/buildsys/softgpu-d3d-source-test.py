#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     An image gets the software Direct3D drivers from one place only
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

import argparse
import itertools
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=pathlib.Path, required=True)
parser.add_argument("--cmake", default="cmake")
args = parser.parse_args()


def extract(path, pattern):
    match = re.search(pattern, (args.root / path).read_text(encoding="utf-8"), re.M | re.S)
    if not match:
        raise ValueError(f"Cannot locate {pattern} in {path}")
    return match.group(0)


config = "sdk/cmake/config.cmake"
options = "\n".join(extract(config, rf"^cmake_dependent_option\({name}\n.*?\" (?:ON|OFF)\)$")
                    for name in ("MESA_LLVMPIPE_FROM_SOURCE", "MESA_GALLIUM_FROM_SOURCE", "MESA_SOFTGPU_D3D"))
available = re.search(r"^set\(_mesa_softgpu_d3d_from_source FALSE\)\n.*?^endif\(\)$",
                      (args.root / config).read_text(encoding="utf-8"), re.M | re.S)
payload_option = extract(config, r"^cmake_dependent_option\(SOFTGPU_D3D_PAYLOAD\n.*?\" (?:ON|OFF)\)$")
options += "\n" + (available.group(0) if available else "") + "\n" + payload_option
reached = extract("dll/opengl/CMakeLists.txt",
                  r"^if\([^\n]*\)\n    if\(EXISTS [^\n]*\)\n(?=        add_subdirectory\(mesa_gallium\)\n)")
built = extract("dll/opengl/mesa_gallium/CMakeLists.txt",
                r"^set\(_mesa_llvmpipe_from_source OFF\)\n.*?^if\(MESA_SOFTGPU_D3D\)\n.*?^endif\(\)$")
included = extract("submodules/CMakeLists.txt",
                   r"^if\([^\n]*\)\n(?=    include\(mesa-llvmpipe-payload\.cmake\)\n)")
packaged = extract("submodules/mesa-llvmpipe-payload.cmake", r"^    if\(NOT \w+ AND EXISTS [^\n]*\)\n")
packaged = re.sub(r" AND EXISTS [^\n]*", ")", packaged)
files = re.search(r"^set\(_payload_d3d_files .*?^endif\(\)$",
                  (args.root / "submodules/mesa-llvmpipe-payload.cmake").read_text(encoding="utf-8"), re.M | re.S)
files = files.group(0) if files else "set(_payload_d3d_files softgpud3d.dll softgpud3d12.dll)"

failures = 0
switch = ("OFF", "ON")
configurations = list(itertools.product(switch, switch, switch, switch, switch, (None, "OFF", "ON")))
for feed, gallium, llvmpipe, source, d3d, payload in configurations:
    script = f"""include(CMakeDependentOption)
set(ARCH amd64)
set(CMAKE_C_COMPILER_ID Clang)
set(_mesa_gallium_source_arch TRUE)
option(ENABLE_MESA_LLVMPIPE "" OFF)
{options}
set(_mesa_softgpu_d3d OFF)
{reached}{built}
    endif()
endif()
set(_packaged OFF)
{files}
{included}{packaged}        set(_packaged "${{_payload_d3d_files}}")
    endif()
endif()
message(STATUS "built=${{_mesa_softgpu_d3d}} packaged=${{_packaged}}")
"""
    defines = [f"-DMESA_GALLIUM_FROM_SOURCE:BOOL={gallium}", f"-DENABLE_MESA_LLVMPIPE:BOOL={llvmpipe}", f"-DMESA_LLVMPIPE_FROM_SOURCE:BOOL={source}",
               f"-DMESA_SOFTGPU_D3D:BOOL={d3d}"]
    if payload:
        defines.append(f"-DSOFTGPU_D3D_PAYLOAD:BOOL={payload}")
    with tempfile.TemporaryDirectory() as directory:
        path = pathlib.Path(directory) / "options.cmake"
        path.write_text(script, encoding="utf-8")
        if feed == "ON":
            mesa = pathlib.Path(directory) / "submodules/mesa"
            mesa.mkdir(parents=True)
            (mesa / "CMakeLists.txt").touch()
        result = subprocess.run([args.cmake, f"-DREACTOS_SOURCE_DIR:PATH={directory}", *defines, "-P", str(path)],
                                check=True, capture_output=True, text=True)
    match = re.search(r"built=(ON|OFF) packaged=([\w.;]+)", result.stdout + result.stderr)
    from_source = feed == "ON" and (d3d == "ON" or (gallium == "ON" and llvmpipe == "ON" and source == "ON"))
    from_payload = not from_source and (payload != "OFF" or (llvmpipe == "ON" and source == "OFF"))
    payload_files = "softgpud3d.dll" + (";softgpud3d12.dll" if "ON" in (llvmpipe, d3d) else "")
    wanted = ("ON" if from_source else "OFF", payload_files if from_payload else "OFF")
    if match.groups() != wanted:
        failures += 1
        print(f"FAIL feed={feed} {' '.join(defines)}: built={match.group(1)} packaged={match.group(2)}, wanted {wanted}")

if failures:
    raise SystemExit(f"{failures} of {len(configurations)} configurations package the wrong software Direct3D drivers")
print("ok: every configuration has the software Direct3D drivers it asks for at most once, its own build first")
