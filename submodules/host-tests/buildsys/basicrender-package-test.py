#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check BasicRender registration and the prebuilt OpenGL ICD
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import csv
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch
import xml.etree.ElementTree as ET
import zipfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cmake", default="cmake")
args = parser.parse_args()
root = args.root.resolve()
sys.dont_write_bytecode = True
sys.path.insert(0, str(root / "sdk/tools"))
import mesa_llvmpipe_msi as msi


def check(condition, message):
    if not condition:
        raise RuntimeError(message)


def check_registry():
    inf = root / "drivers/directx/softgpu/softgpu_root_reg.inf"
    with inf.open(encoding="utf-8-sig") as stream:
        rows = [r for r in csv.reader(stream) if len(r) >= 5 and r[2] in ("OpenGLDriverName", "OpenGLDriverNameWow")]
    keys = {r[1] for r in rows}
    check(len(keys) == 3 and len(rows) == 6, "Expected service, Device0 and class ICD pairs")
    for key in keys:
        check({(r[2], r[4]) for r in rows if r[1] == key} ==
              {("OpenGLDriverName", "mesa_gallium.dll"), ("OpenGLDriverNameWow", "mesa_gallium.dll")},
              f"Wrong BasicRender ICD pair in {key}")


def check_image(work, payload):
    (work / "CMakeLists.txt").write_text("""
cmake_minimum_required(VERSION 3.20)
project(icd NONE)
set(ARCH amd64)
set(REACTOS_SOURCE_DIR "${CMAKE_SOURCE_DIR}")
function(add_cd_file)
    cmake_parse_arguments(P "" "FILE;DESTINATION;NAME_ON_CD" "" ${ARGN})
    if(P_DESTINATION STREQUAL "reactos/system32")
        get_filename_component(name "${P_FILE}" NAME)
        if(P_NAME_ON_CD)
            set(name "${P_NAME_ON_CD}")
        endif()
        configure_file("${P_FILE}" "image/${name}" COPYONLY)
    endif()
endfunction()
function(add_registry_inf)
    message(FATAL_ERROR "Unexpected global ICD registration")
endfunction()
include("${ROOT}/submodules/mesa-llvmpipe-payload.cmake")
get_property(files GLOBAL PROPERTY CI_SYSTEM_FILES)
file(WRITE "${CMAKE_BINARY_DIR}/catalog" "${files}")
""", encoding="utf-8")
    for mode in ("prebuilt", "disabled", "source", "mixed", "arm64ec"):
        out = work / mode
        if mode == "mixed":
            feed = work / "submodules/mesa/CMakeLists.txt"
            feed.parent.mkdir(parents=True)
            feed.touch()
        subprocess.run([args.cmake, "-S", str(work), "-B", str(out), f"-DROOT={root.as_posix()}",
                        f"-DMESA_LLVMPIPE_PAYLOAD={payload.as_posix()}",
                        f"-DENABLE_MESA_LLVMPIPE={int(mode != 'disabled')}",
                        f"-DMESA_GALLIUM_FROM_SOURCE={int(mode in ('source', 'mixed'))}",
                        f"-DMESA_LLVMPIPE_FROM_SOURCE={int(mode == 'source')}",
                        f"-DARM64EC_RUNTIME={int(mode == 'arm64ec')}"], check=True)
        image = out / "image"
        catalog = [Path(f) for f in (out / "catalog").read_text().split(";") if f]
        expected = mode == "prebuilt"
        check((image / "mesa_gallium.dll").exists() == expected, mode)
        check(not (image / "mesa_llvmpipe.dll").exists(), mode)
        check([f.name for f in catalog if f.name.startswith("mesa_")] ==
              (["mesa_gallium.dll"] if expected else []), mode)
        if expected:
            check((image / "mesa_gallium.dll").read_bytes() == b"icd", mode)
        check((image / "vulkan_lvp.dll").exists() == (mode in ("mixed", "prebuilt")), mode)


def check_installer(work, payload):
    check(msi.product_version("26.2.2-4") == "26.2.516", "MSI patch/revision packing")
    check(msi.product_version("26.2.2-5") == "26.2.517", "MSI revision upgrade")
    try:
        msi.product_version("26.2.2-256")
    except ValueError:
        pass
    else:
        raise RuntimeError("MSI revision overflow")

    def inspect(command, **kwargs):
        if command[0] == "msibuild":
            return
        check(command[0] == "wixl", "Unexpected packaging tool")
        tree = ET.parse(command[-1])
        files = [Path(f.attrib["Source"]) for f in tree.findall(".//{*}File")]
        check(not tree.findall(".//{*}RegistryValue"), "MSI must leave driver registration intact")
        check(sum(f.name == "mesa_gallium.dll" for f in files) == 1, "Missing BasicRender ICD")
        check(all(f.name != "mesa_llvmpipe.dll" for f in files), "Old filename in MSI")
        for f in files:
            check((Path(command[-1]).parent / f).is_file(), str(f))
        Path(command[command.index("-o") + 1]).touch()

    for arch in msi.MSI_ARCH:
        argv = ["msi", "--zip", str(payload), "--out", str(work), "--arch", arch, "--release", "26.2.2-5"]
        with patch.object(sys, "argv", argv), patch.object(msi.shutil, "which", return_value=True), \
             patch.object(msi.subprocess, "run", side_effect=inspect) as run:
            msi.main()
            check(run.call_count == (2 if arch == "arm64" else 1), arch)


with tempfile.TemporaryDirectory() as tmp:
    directory = Path(tmp)
    archive = directory / "payload.zip"
    with zipfile.ZipFile(archive, "w") as package:
        package.writestr("system32/mesa_llvmpipe.dll", b"icd")
        package.writestr("system32/vulkan_lvp.dll", b"vulkan")
        package.writestr("system32/lvp_icd.json", b"{}")
        package.writestr("licenses/notice", b"license")
    check_registry()
    check_image(directory, archive)
    check_installer(directory, archive)
