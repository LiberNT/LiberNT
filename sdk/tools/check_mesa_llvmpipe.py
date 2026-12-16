#!/usr/bin/env python3
# PROJECT:     LiberNT Mesa packaging tools
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check BasicRender registration and the prebuilt OpenGL ICD
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import csv
import hashlib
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
parser.add_argument("--windows-msi", type=Path, help="Only test AppSearch on a built MSI containing all three drivers")
parser.add_argument("--upgrade-msis", type=Path, nargs=2, metavar=("OLD", "NEW"),
                    help="Check driver ownership across two built packages with msiinfo")
parser.add_argument("--lifecycle", nargs=7,
                    metavar=("FORMAT", "FIRST_ZIP", "NEXT_ZIP", "BEFORE", "INSTALLED", "UPGRADED", "REMOVED"),
                    help="Compare payloads with four driver sha256sum manifests from a guest")
args = parser.parse_args()
root = args.root.resolve()
sys.dont_write_bytecode = True
sys.path.insert(0, str(root / "sdk/tools"))
import mesa_llvmpipe_msi as msi


def check(condition, message):
    if not condition:
        raise RuntimeError(message)


def check_appsearch(package):
    # Exercise the serialized locator tables with Windows Installer. No
    # installation actions run and the search stays inside the fixture.
    import ctypes
    import itertools

    installer = ctypes.WinDLL("msi")
    drivers = ("mesa_gallium", "softgpud3d", "softgpud3d12")

    def success(code):
        if code:
            raise ctypes.WinError(code)

    for present in itertools.product((False, True), repeat=len(drivers)):
        with tempfile.TemporaryDirectory() as tmp:
            for stem, exists in zip(drivers, present):
                if exists:
                    (Path(tmp) / (stem + ".dll")).write_bytes(b"image")
            handle = ctypes.c_uint()
            # MSIOPENPACKAGEFLAGS_IGNOREMACHINESTATE
            success(installer.MsiOpenPackageExW(str(package.resolve()), 1, ctypes.byref(handle)))
            try:
                success(installer.MsiSetPropertyW(handle, "System64Folder", tmp + "\\"))
                success(installer.MsiDoActionW(handle, "AppSearch"))
                for stem, exists in zip(drivers, present):
                    value = ctypes.create_unicode_buffer(32768)
                    size = ctypes.c_uint(len(value))
                    success(installer.MsiGetPropertyW(handle, stem + "_found", value, ctypes.byref(size)))
                    expected = Path(tmp) / (stem + ".dll") if exists else None
                    actual = Path(value.value) if value.value else None
                    check(actual == expected, f"{stem} search returned {actual}, expected {expected}")
            finally:
                installer.MsiCloseHandle(handle)


def check_upgrade(old, new):
    def rows(package, table):
        text = subprocess.check_output(["msiinfo", "export", str(package), table], text=True)
        fields, _, _, *records = csv.reader(text.splitlines(), delimiter="\t")
        return [dict(zip(fields, record)) for record in records]

    def components(package):
        ids = {row["Component"]: row["ComponentId"] for row in rows(package, "Component")}
        return {row["FileName"]: ids[row["Component_"]] for row in rows(package, "File")}

    def upgrade_code(package):
        return next(row["Value"] for row in rows(package, "Property") if row["Property"] == "UpgradeCode")

    check(upgrade_code(old) == upgrade_code(new), "Packages belong to different upgrade families")
    sequence = {row["Action"]: int(row["Sequence"]) for row in rows(new, "InstallExecuteSequence")
                if row["Action"] in ("AppSearch", "CostFinalize", "RemoveExistingProducts")}
    check(0 < sequence["AppSearch"] < sequence["CostFinalize"] < sequence["RemoveExistingProducts"],
          "Check ownership before costing and removal")
    previous, current = components(old), components(new)
    check("mesa_llvmpipe.dll" in previous and "mesa_gallium.dll" in current and
          "mesa_llvmpipe.dll" not in current, "Expected a legacy to BasicRender ICD upgrade")
    locators = {row["Signature_"]: row["ComponentId"] for row in rows(new, "CompLocator") if row["Type"] == "1"}
    searches = rows(new, "AppSearch")
    for name in ("softgpud3d.dll", "softgpud3d12.dll"):
        check(previous[name] == current[name], f"Changed component ID for {name} on upgrade")
        owners = {locators[row["Signature_"]] for row in searches
                  if row["Property"] == Path(name).stem + "_owned"}
        check(owners == {previous[name]}, f"Wrong upgrade owners for {name}: {owners}")


def check_lifecycle(initial_format, first, second, before, installed, upgraded, removed):
    legacy = "mesa_llvmpipe.dll"
    current = "mesa_gallium.dll"
    drivers = (legacy, "softgpud3d.dll", "softgpud3d12.dll")

    def snapshot(path):
        files = {}
        for line in Path(path).read_text().splitlines():
            digest, filename = line.split(maxsplit=1)
            name = Path(filename.replace("\\", "/")).name.lower()
            check(name in (*drivers, current) and name not in files, f"Unexpected entry in {path}: {line}")
            check(len(digest) == 64 and len(bytes.fromhex(digest)) == 32, f"Invalid SHA-256 in {path}")
            files[name] = digest.lower()
        return files

    image = snapshot(before)
    check(initial_format in ("legacy", "current"), "Expected legacy or current as the first package format")
    check(not image or (initial_format == "current" and set(image) == {current, "softgpud3d.dll"}),
          "Expected a clean image or the mixed WGL and D3D11 fixture")
    first_icd = legacy if initial_format == "legacy" else current
    for payload, manifest, icd in ((first, installed, first_icd), (second, upgraded, current)):
        actual = snapshot(manifest)
        expected = image.copy()
        with zipfile.ZipFile(payload) as archive:
            for name in drivers:
                target = icd if name == legacy else name
                digest = hashlib.sha256(archive.read("system32/" + name)).hexdigest()
                expected.setdefault(target, digest)
        check(actual == expected, f"Wrong installed driver contents in {manifest}")
    check(snapshot(removed) == image, "Uninstall did not restore the original driver set and contents")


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

    # File and Component tables of the master 26.2.2-4 MSI. AppSearch must
    # recognize these owners before RemoveExistingProducts removes the files.
    previous = {
        "softgpud3d.dll": "F832594A-A0D2-5FE4-8862-7E6A78060C68",
        "softgpud3d12.dll": "F087950A-99E4-510D-AD7E-15C836AAB288",
    }
    identities = {}
    drivers = ("mesa_gallium.dll", "softgpud3d.dll", "softgpud3d12.dll")

    def inspect(command, **kwargs):
        if command[0] == "msibuild":
            if "-i" in command:
                table = Path(command[command.index("-i") + 1])
                with table.open(newline="") as stream:
                    locator[:] = list(csv.reader(stream, delimiter="\t"))
            return
        check(command[0] == "wixl", "Unexpected packaging tool")
        tree = ET.parse(command[-1])
        files = [Path(f.attrib["Source"]) for f in tree.findall(".//{*}File")]
        for component in tree.findall(".//{*}Component"):
            name = Path(component.find("{*}File").attrib["Source"]).name
            if name in drivers:
                guid = component.attrib["Guid"]
                check(guid != "*" and identities.setdefault((arch, name), guid) == guid, name)
                components[name] = component.attrib["Id"]
        check(not tree.findall(".//{*}RegistryValue"), "MSI must leave driver registration intact")
        check(sum(f.name == "mesa_gallium.dll" for f in files) == 1, "Missing BasicRender ICD")
        check(all(f.name != "mesa_llvmpipe.dll" for f in files), "Old filename in MSI")
        for f in files:
            check((Path(command[-1]).parent / f).is_file(), str(f))
        Path(command[command.index("-o") + 1]).touch()

    for arch in msi.MSI_ARCH:
        for release in ("26.2.2-4", "26.2.2-5"):
            components = {}
            locator = []
            argv = ["msi", "--zip", str(payload), "--out", str(work), "--arch", arch, "--release", release]
            with patch.object(sys, "argv", argv), patch.object(msi.shutil, "which", return_value=True), \
                 patch.object(msi.subprocess, "run", side_effect=inspect) as run:
                msi.main()
                queries = [q for call in run.call_args_list if "-q" in call.args[0] for q in call.args[0][3:]]
            check(run.call_count == (3 if arch == "arm64" else 2), arch)
            check(any("AppSearch" in q and "InstallExecuteSequence" in q for q in queries), arch)
            check(locator[:3] == [
                ["Signature_", "Parent", "Path", "Depth"],
                ["s72", "S72", "S255", "I2"],
                ["DrLocator", "Signature_", "Parent", "Path"],
            ], "Invalid DrLocator import")
            check(len(locator) == 3 + len(drivers), "Unexpected directory searches")
            for name in drivers:
                stem = Path(name).stem
                check(any("Signature" in q and name in q and stem + "_found" in q for q in queries), name)
                check([stem + "_found", "", "[System64Folder]", "0"] in locator[3:], name)
                guid = identities[arch, name]
                if name in previous:
                    check(guid == previous[name], f"Legacy ID changed for {name}")
                check(any(f"VALUES ('{stem}_owned', '{{{guid}}}', 1)" in q for q in queries), name)
                check(any(f"VALUES ('{stem}_owned', '{stem}_owned')" in q for q in queries), name)
                condition = f"NOT {stem}_found OR {stem}_owned"
                check(any(condition in q and f"'{components[name]}'" in q for q in queries), name)
    check(len(set(identities.values())) == len(previous) + len(msi.MSI_ARCH), "Driver component GUID collision")


if args.lifecycle:
    check_lifecycle(*args.lifecycle)
    sys.exit(0)

if args.upgrade_msis:
    check_upgrade(*args.upgrade_msis)
    sys.exit(0)

if args.windows_msi:
    check_appsearch(args.windows_msi)
    sys.exit(0)

with tempfile.TemporaryDirectory() as tmp:
    directory = Path(tmp)
    archive = directory / "payload.zip"
    with zipfile.ZipFile(archive, "w") as package:
        package.writestr("system32/mesa_llvmpipe.dll", b"icd")
        package.writestr("system32/vulkan_lvp.dll", b"vulkan")
        package.writestr("system32/lvp_icd.json", b"{}")
        package.writestr("system32/softgpud3d.dll", b"d3d")
        package.writestr("system32/softgpud3d12.dll", b"d3d12")
        package.writestr("licenses/notice", b"license")
    with patch.object(msi.subprocess, "run") as run:
        msi.protect_drivers(directory / "empty.msi", {})
        run.assert_not_called()
    check_registry()
    check_image(directory, archive)
    check_installer(directory, archive)
