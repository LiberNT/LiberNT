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
                    for name in ("MESA_LLVMPIPE_FROM_SOURCE", "MESA_SOFTGPU_D3D", "SOFTGPU_D3D_PAYLOAD"))
built = extract("dll/opengl/mesa_gallium/CMakeLists.txt",
                r"^set\(_mesa_llvmpipe_from_source OFF\)\n.*?^if\(MESA_SOFTGPU_D3D\)\n.*?^endif\(\)$")
included = extract("submodules/CMakeLists.txt",
                   r"^if\([^\n]*\)\n(?=    include\(mesa-llvmpipe-payload\.cmake\)\n)")
packaged = extract("submodules/mesa-llvmpipe-payload.cmake", r"^    if\(NOT MESA_SOFTGPU_D3D AND EXISTS [^\n]*\)\n")
packaged = re.sub(r" AND EXISTS [^\n]*", ")", packaged)

failures = 0
for llvmpipe, source, d3d, payload in itertools.product(("OFF", "ON"), ("OFF", "ON"), ("OFF", "ON"), (None, "OFF", "ON")):
    script = f"""include(CMakeDependentOption)
set(ARCH amd64)
set(CMAKE_C_COMPILER_ID Clang)
option(ENABLE_MESA_LLVMPIPE "" OFF)
{options}
{built}
set(_packaged OFF)
{included}{packaged}        set(_packaged ON)
    endif()
endif()
message(STATUS "built=${{_mesa_softgpu_d3d}} packaged=${{_packaged}}")
"""
    defines = [f"-DENABLE_MESA_LLVMPIPE:BOOL={llvmpipe}", f"-DMESA_LLVMPIPE_FROM_SOURCE:BOOL={source}",
               f"-DMESA_SOFTGPU_D3D:BOOL={d3d}"]
    if payload:
        defines.append(f"-DSOFTGPU_D3D_PAYLOAD:BOOL={payload}")
    with tempfile.TemporaryDirectory() as directory:
        path = pathlib.Path(directory) / "options.cmake"
        path.write_text(script, encoding="utf-8")
        result = subprocess.run([args.cmake, *defines, "-P", str(path)], check=True, capture_output=True, text=True)
    match = re.search(r"built=(ON|OFF) packaged=(ON|OFF)", result.stdout + result.stderr)
    copies = match.groups().count("ON")
    expected = d3d == "ON" or (llvmpipe == "ON" and source == "ON")
    wanted = ("ON", "OFF") if expected else ("OFF", "OFF" if payload == "OFF" and llvmpipe == "OFF" else "ON")
    if match.groups() != wanted:
        failures += 1
        print(f"FAIL {' '.join(defines)}: built={match.group(1)} packaged={match.group(2)}, {copies} copies")

if failures:
    raise SystemExit(f"{failures} of 24 configurations package the wrong software Direct3D drivers")
print("ok: every configuration has the software Direct3D drivers at most once, its own build first")
