# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check offline BasicRender staging and first-boot component selection
# COPYRIGHT:   Copyright 2026 LiberNT

import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import uuid
import zipfile
from pathlib import Path

source, build = map(Path, sys.argv[1:3])
sys.path.insert(0, str(source / "sdk/tools"))
from validate_softgpu import validate


class BasicRender(unittest.TestCase):
    def test_incremental_package(self):
        with tempfile.TemporaryDirectory() as directory:
            tmp = Path(directory)
            archive = tmp / "shared.zip"
            driver = tmp / "stage/system32/mesa_swcore.dll"
            script = tmp / "unpack.cmake"
            script.write_text(f'include("{source.as_posix()}/submodules/mesa-llvmpipe-unpack.cmake")\n'
                              '_mesa_unpack_payload("shared.zip" "stage" "${CMAKE_CURRENT_LIST_DIR}/licenses.zip")\n')
            for revision in (b"first", b"second"):
                with zipfile.ZipFile(archive, "w") as package:
                    package.writestr(zipfile.ZipInfo("system32/mesa_swcore.dll"), revision)
                    package.writestr(zipfile.ZipInfo("licenses/test"), revision)
                subprocess.run(["cmake", "-P", script], cwd=tmp, check=True)
                self.assertEqual(driver.read_bytes(), revision)
                with zipfile.ZipFile(tmp / "licenses.zip") as licenses:
                    self.assertEqual(licenses.read("licenses/test"), revision)
                if revision == b"first":
                    os.utime(driver, (946684800, 946684800))
                else:
                    self.assertGreater(driver.stat().st_mtime, 946684800)
            os.utime(driver, (946684800, 946684800))
            subprocess.run(["cmake", "-P", script], cwd=tmp, check=True)
            self.assertEqual(driver.stat().st_mtime, 946684800)
            driver.unlink()
            subprocess.run(["cmake", "-P", script], cwd=tmp, check=True)
            self.assertEqual(driver.read_bytes(), b"second")

    def test_windows_loader_feed(self):
        cmd = (source / "configure.cmd").read_text()
        fetch = cmd.index('scripts/feeds" update mesa')
        self.assertLess(fetch, cmd.index("cmake -G "))
        self.assertIn("submodules/mesa/include/vulkan/vulkan.h", cmd[:fetch])
        attrs = (source / ".gitattributes").read_text().splitlines()
        for path in ("scripts/feeds", "feeds.conf.default"):
            self.assertIn(path + " text eol=lf", attrs)

        workflow = (source / ".github/workflows/build.yml").read_text()
        step = workflow.split("call configure.cmd", 1)[1].splitlines()
        self.assertEqual(step[1].strip(), "if errorlevel 1 exit /b 1")

    def test_wow64_override_requires_native(self):
        with tempfile.TemporaryDirectory() as directory:
            script = Path(directory) / "config.cmake"
            script.write_text(f'''cmake_minimum_required(VERSION 3.24)
include(CMakeDependentOption)
set(REACTOS_SOURCE_DIR "{source.as_posix()}")
set(ARCH amd64)
set(CMAKE_C_COMPILER_ID Clang)
set(ENABLE_WOW64 ON)
set(MESA_LLVMPIPE_WOW64_PAYLOAD "local-i386.zip")
include("${{REACTOS_SOURCE_DIR}}/sdk/cmake/config.cmake")
''')
            result = subprocess.run(["cmake", "-P", script], cwd=directory, text=True, capture_output=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("MESA_LLVMPIPE_WOW64_PAYLOAD requires", result.stderr)

    def test_missing_loader(self):
        with tempfile.TemporaryDirectory() as directory:
            script = Path(directory) / "loader.cmake"
            script.write_text('function(add_subdirectory)\nendfunction()\n'
                              'set(REACTOS_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}")\n'
                              f'include("{source.as_posix()}/dll/win32/CMakeLists.txt")\n')
            for option in ("SOFTGPU_D3D_PAYLOAD", "MESA_SWCORE_BUILTIN", "ENABLE_MESA_LLVMPIPE"):
                with self.subTest(option=option):
                    result = subprocess.run(["cmake", f"-D{option}=ON", "-P", script],
                                            capture_output=True, text=True)
                    self.assertNotEqual(result.returncode, 0)
                    self.assertIn("vulkan-1", result.stderr)

    def test_no_graphics_offer(self):
        apps = (source / "base/setup/libernt/oobeapps.inf").read_text()
        self.assertNotRegex(apps, r"(?i)llvmpipe|softwaregraphics|softgpud3d|vulkan_lvp")

    @unittest.skipUnless(shutil.which("node"), "JScript host fixture needs Node.js")
    def test_legacy_msi_check(self):
        # The retired MSI builder generated UpgradeCode from the ABI, not the release.
        namespace = uuid.UUID("9a4c2f7e-51d3-4b8a-8e16-7c0d3f5b2a91")
        codes = ["{" + str(uuid.uuid5(namespace, arch)).upper() + "}"
                 for arch in ("amd64", "arm64", "riscv64")]
        checker = source / "sdk/tools/check_basicrender.js"
        fixture = """
const fs = require('fs'), vm = require('vm');
const codes = JSON.parse(process.argv[2]);
const outputs = [];
const WScript = {
    CreateObject(name) {
        if (name !== 'WindowsInstaller.Installer') throw Error(name);
        return { RelatedProducts(code) {
            if (!codes.includes(code) || process.argv[3] === 'error') throw Error(code);
            return { Count: code === process.argv[3] ? 2 : 0 };
        }};
    },
    Echo(message) { outputs.push(message); },
    Quit(status) { console.log(JSON.stringify([status, outputs])); }
};
vm.runInNewContext(fs.readFileSync(process.argv[1], 'utf8'), {WScript});
"""
        for installed, expected in [("", 0), ("error", 1)] + [(code, 2) for code in codes]:
            with self.subTest(installed=installed):
                output = subprocess.check_output(["node", "-e", fixture, checker, json.dumps(codes), installed])
                status, messages = json.loads(output)
                self.assertEqual(status, expected)
                self.assertTrue(messages)

    def test_msi_input(self):
        with tempfile.TemporaryDirectory() as directory:
            archive = Path(directory) / "payload.zip"
            for layout, extra in ((None, None), ("swcore-v1", None),
                                  (None, "mesa_swcore.dll"), (None, "Vulkan-1.DLL")):
                with self.subTest(layout=layout, extra=extra):
                    with zipfile.ZipFile(archive, "w") as package:
                        for name in ("mesa_llvmpipe.dll", "vulkan_lvp.dll", "lvp_icd.json"):
                            package.writestr("system32/" + name, b"fixture")
                        package.writestr("payload.json", json.dumps({"layout": layout} if layout else {}))
                        if extra:
                            package.writestr("system32/" + extra, b"fixture")
                    result = subprocess.run(
                        [sys.executable, source / "sdk/tools/mesa_llvmpipe_msi.py", "--zip", archive,
                         "--arch", "amd64", "--release", "26.2.2-5", "--out", directory],
                        env={**os.environ, "PATH": ""}, capture_output=True, text=True)
                    self.assertNotEqual(result.returncode, 0)
                    self.assertIn("system image", result.stderr)
                    self.assertFalse(list(Path(directory).glob("*.msi")))

    def test_system_loader(self):
        for config in sys.argv[3:] or ["Debug"]:
            for image in ("preinstall", "bootcd", "livecd"):
                entries = {}
                for suffix in ("", ".optional"):
                    manifest = build / f"boot/{image}{suffix}.{config}.lst"
                    for line in manifest.read_text().splitlines():
                        dest, _, origin = line.partition("=")
                        entries.setdefault(dest.lower(), []).append((suffix, Path(origin)))
                for directory, root in (("system32", build), ("syswow64", build / "_wow64_i386")):
                    prefix = f"reactos/{directory}/"
                    loaders = entries.get(prefix + "vulkan-1.dll", [])
                    if not loaders and (prefix + "kernel32.dll" not in entries or
                                        not (source / "submodules/mesa/include/vulkan/vulkan.h").exists()):
                        continue
                    with self.subTest(config=config, image=image, directory=directory):
                        self.assertEqual(len(loaders), 1, loaders)
                        suffix, path = loaders[0]
                        self.assertEqual(suffix, "")
                        self.assertEqual(path.name, "vulkan-1.dll")
                        self.assertIn(root / "dll/win32/vulkan-1", path.parents)

    def test_image(self):
        for config in sys.argv[3:] or ["Debug"]:
            with self.subTest(config=config):
                self.check_images(config)

    def check_images(self, config):
        apps = source / "base/setup/libernt/oobeapps.inf"
        cache = dict(line.split("=", 1) for line in (build / "CMakeCache.txt").read_text().splitlines()
                     if "=" in line and not line.startswith(("#", "//")))
        arch = cache["ARCH:STRING"]
        shared = arch in ("amd64", "i386", "arm64", "riscv64")
        def enabled(name):
            return cache.get(name + ":BOOL", "").upper() in ("ON", "TRUE", "1", "YES", "Y")
        wow_zip = shared and enabled("ENABLE_WOW64")
        images = {}
        system = "reactos/system32/"
        wow = "reactos/syswow64/"
        drivers = ("mesa_swcore.dll", "softgpud3d.dll", "softgpud3d12.dll",
                   "mesa_llvmpipe.dll", "vulkan_lvp.dll", "lvp_icd.json")
        core = system + "mesa_swcore.dll"
        oobe = system + "oobe/oobeapps.inf"
        unique = {system + name for name in drivers} | {oobe}
        if wow_zip:
            unique.update(wow + name for name in drivers)
        for image in ("preinstall", "bootcd", "livecd"):
            lines = (build / f"boot/{image}.{config}.lst").read_text().splitlines()
            files = {}
            for line in lines:
                path, _, origin = line.partition("=")
                self.assertNotEqual(Path(path).name.lower(), "check_basicrender.js")
                if path.lower() in unique:
                    path = path.lower()
                    self.assertNotIn(path, files.keys(), image)
                files[path] = origin
            if core in files:
                optional = (build / f"boot/{image}.optional.{config}.lst").read_text().splitlines()
                self.assertFalse(unique.intersection(line.partition("=")[0].lower() for line in optional), image)
            images[image] = files
        if shared:
            for image, files in images.items():
                self.assertTrue(core in files, f"{image} missing {core}")
                if wow_zip:
                    self.assertTrue(wow + "mesa_swcore.dll" in files, f"{image} missing WoW64 core")
        if not any(core in files for files in images.values()):
            for image, files in images.items():
                self.assertEqual(Path(files[oobe]), apps, image)
            return

        root = Path(images["preinstall"][core]).parent
        validate(root.parent, arch, arch == "arm64" and enabled("ENABLE_FEX_ARM64EC"))
        catalog = (build / f"sdk/lib/ci/catalog-{config}.txt").read_text().splitlines()
        if wow_zip:
            wow_root = Path(images["preinstall"][wow + "mesa_swcore.dll"]).parent
            self.assertNotEqual(root, wow_root)
            validate(wow_root.parent, "i386")
        runtimes = ("dxgi.dll", "d3d10.dll", "d3d10_1.dll", "d3d10core.dll", "d3d11.dll", "d3d12.dll",
                    "opengl32.dll", "vulkan-1.dll", "drivers/BasicDisplay.sys", "drivers/BasicRender.sys")
        required = {system + name for name in runtimes}
        required.add("reactos/3rdParty/mesa-llvmpipe-licenses.zip")
        if wow_zip:
            required.add("reactos/3rdParty/mesa-llvmpipe-wow64-licenses.zip")
            required.update("reactos/SysWOW64/" + name for name in runtimes if name.endswith(".dll"))
        for image, files in images.items():
            with self.subTest(image=image):
                for name in drivers:
                    self.assertEqual(Path(files[system + name]), root / name)
                    if wow_zip:
                        self.assertEqual(Path(files[wow + name]), wow_root / name)
                    if name.endswith(".dll"):
                        self.assertIn(files[system + name], catalog)
                        if wow_zip:
                            self.assertIn(files[wow + name], catalog)
                self.assertFalse(required.difference(files))
                self.assertEqual(Path(files[oobe]), apps, image)
        registry = (build / "drivers/directx/softgpu_root_reg.inf").read_text()
        self.assertEqual(registry.count('"OpenGLDriverName",0x00000000,"mesa_llvmpipe.dll"'), 3)
        if wow_zip:
            self.assertEqual(registry.count('"OpenGLDriverNameWow",0x00000000,"mesa_llvmpipe.dll"'), 3)
            self.assertEqual(registry.count(r'"VulkanDriverNameWow",0x00010000,"%SystemRoot%\SysWOW64\lvp_icd.json"'), 3)
            self.assertEqual(registry.count('"UserModeDriverNameWow",0x00010000,"<>","softgpud3d.dll",'
                                            '"softgpud3d.dll","softgpud3d12.dll"'), 3)
        self.assertEqual(registry.count(r'"VulkanDriverName",0x00010000,"%SystemRoot%\System32\lvp_icd.json"'), 3)
        self.assertEqual(registry.count('"UserModeDriverName",0x00010000,"<>","softgpud3d.dll",'
                                        '"softgpud3d.dll","softgpud3d12.dll"'), 3)

    def test_bad_prefab(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            files = {}
            manifest = {"layout": "swcore-v1", "arch": "amd64", "files": files}
            names = ("system32/mesa_swcore.dll", "system32/softgpud3d.dll", "system32/softgpud3d12.dll",
                     "system32/vulkan_lvp.dll", "system32/mesa_llvmpipe.dll", "system32/lvp_icd.json",
                     "licenses/LLVM-LICENSE.TXT", "licenses/Mesa-LICENSE.rst", "licenses/DirectX-Headers-LICENSE.txt")
            for name in names:
                (root / name).parent.mkdir(exist_ok=True)
                (root / name).write_bytes(b"fixture")
                files[name] = hashlib.sha256(b"fixture").hexdigest()
            (root / "payload.json").write_text(json.dumps(manifest))
            with self.assertRaisesRegex(ValueError, "expected a swcore-v1 prefab"):
                validate(root, "arm64")
            (root / "system32/lvp_icd.json").write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "hash mismatch"):
                validate(root, "amd64")
            (root / "system32/mesa_swcore.dll").unlink()
            with self.assertRaisesRegex(ValueError, "file set"):
                validate(root, "amd64")

    def write_prefab(self, root, arch, machine, magic=0x20b):
        (root / "system32").mkdir(exist_ok=True)
        (root / "licenses").mkdir(exist_ok=True)
        image = bytearray(512)
        image[:2] = b"MZ"
        struct.pack_into("<I", image, 0x3c, 0x80)
        struct.pack_into("<4sH14xHHH", image, 0x80, b"PE\0\0", machine, 240, 0x2000, magic)
        for name in ("mesa_swcore", "softgpud3d", "softgpud3d12", "mesa_llvmpipe", "vulkan_lvp"):
            (root / f"system32/{name}.dll").write_bytes(image)
        (root / "system32/lvp_icd.json").write_text('{"ICD":{"library_path":"vulkan_lvp.dll"}}')
        for name in ("LLVM-LICENSE.TXT", "Mesa-LICENSE.rst", "DirectX-Headers-LICENSE.txt"):
            (root / "licenses" / name).write_bytes(b"fixture")
        files = {p.relative_to(root).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
                 for p in root.rglob("*") if p.is_file() and p.name != "payload.json"}
        (root / "payload.json").write_text(json.dumps({"layout": "swcore-v1", "arch": arch, "files": files}))

    def test_riscv64(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            self.write_prefab(root, "riscv64", 0x5064)
            validate(root, "riscv64")
            for machine, magic in ((0xaa64, 0x20b), (0x5064, 0x10b)):
                with self.subTest(machine=machine, magic=magic):
                    self.write_prefab(root, "riscv64", machine, magic)
                    with self.assertRaisesRegex(ValueError, "not a riscv64 DLL"):
                        validate(root, "riscv64")

    def test_arm(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            self.write_prefab(root, "arm", 0x1c4, 0x10b)
            validate(root, "arm")
            for machine, magic in ((0x14c, 0x10b), (0x1c4, 0x20b)):
                with self.subTest(machine=machine, magic=magic):
                    self.write_prefab(root, "arm", machine, magic)
                    with self.assertRaisesRegex(ValueError, "not a arm DLL"):
                        validate(root, "arm")

    def test_basicrender_release(self):
        with tempfile.TemporaryDirectory() as directory:
            tmp = Path(directory)
            script = tmp / "release.cmake"
            script.write_text(f'''cmake_minimum_required(VERSION 3.24)
set(REACTOS_SOURCE_DIR "{source.as_posix()}")
set(REACTOS_BINARY_DIR "${{CMAKE_CURRENT_LIST_DIR}}")
set(ARCH amd64)
set(ENABLE_WOW64 ON)
set(BASICRENDER_RELEASE 1-test)
include("${{REACTOS_SOURCE_DIR}}/submodules/payload-download.cmake")
function(libernt_download_payload repo tag name path hash error)
    file(SHA256 "${{path}}" actual)
    if(NOT tag STREQUAL "basicrender-1-test" OR NOT actual STREQUAL hash)
        message(FATAL_ERROR "Unexpected release or hash")
    endif()
    set(${{error}} "" PARENT_SCOPE)
endfunction()
function(add_cd_file)
endfunction()
function(add_registry_inf)
endfunction()
include("${{REACTOS_SOURCE_DIR}}/submodules/mesa-llvmpipe-payload.cmake")
if(NOT MESA_SWCORE_BUILTIN OR NOT MESA_SWCORE_WOW64)
    message(FATAL_ERROR "Missing BasicRender ABI")
endif()
''')
            args = ["cmake"]
            cache = tmp / "submodules/mesa-llvmpipe-payload"
            cache.mkdir(parents=True)
            for arch, machine, magic in (("amd64", 0x8664, 0x20b), ("i386", 0x14c, 0x10b)):
                root = tmp / arch
                root.mkdir()
                self.write_prefab(root, arch, machine, magic)
                manifest = root / "payload.json"
                data = json.loads(manifest.read_text())
                data["release"] = "1-test"
                manifest.write_text(json.dumps(data))
                archive = cache / f"libernt-basicrender-1-test-{arch}.zip"
                with zipfile.ZipFile(archive, "w") as package:
                    for path in root.rglob("*"):
                        if path.is_file():
                            package.write(path, path.relative_to(root))
                args.append(f"-DBASICRENDER_SHA256_{arch}={hashlib.sha256(archive.read_bytes()).hexdigest()}")
            for opts, error in ((args[:-1], "BASICRENDER_SHA256_i386"), (args, None)):
                result = subprocess.run([*opts, "-P", script], capture_output=True, text=True)
                if error:
                    self.assertNotEqual(result.returncode, 0)
                    self.assertIn(error, result.stderr)
                else:
                    self.assertEqual(result.returncode, 0, result.stderr)

    def test_native_only_arm64(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            self.write_prefab(root, "arm64", 0xaa64)
            validate(root, "arm64")
            command = [sys.executable, source / "sdk/tools/validate_softgpu.py", root, "arm64", "--require-arm64x"]
            result = subprocess.run(command, capture_output=True, text=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("ARM64X", result.stderr)


if __name__ == "__main__":
    unittest.main(argv=sys.argv[:1])
