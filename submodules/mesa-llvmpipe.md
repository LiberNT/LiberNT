<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- SPDX-FileCopyrightText: 2026 Ahmed ARIF -->

# BasicRender software graphics in LiberNT

[EARZU CHAN](https://github.com/EarzuChan) led the
[BasicDisplay and BasicRender split and the move to a Direct3D-only DWM](https://github.com/LiberNT/LiberNT/pull/2043).
BasicDisplay handles scanout. BasicRender exposes the software drivers.
Sharing `mesa_swcore.dll` across the four graphics APIs does not merge
the two adapters or change which one an application selects.

Fetch the vendored `submodules/mesa` source with `scripts/feeds update mesa`,
using the entry in `feeds.conf` or `feeds.conf.default`. Its upstream base is
Mesa **26.2.2**, commit `3281a69a8bfd9f997e91c15ed0e6290cae12dd32`, released
2026-09-02.
The original upstream is https://gitlab.freedesktop.org/mesa/mesa.git.
Mesa's licenses and authorship are unchanged. This integration note's GPL
notice does not relicense Mesa or LLVM.

The source feed contains the Windows WGL, Raspberry Pi VC4/V3D D3DKMT and
ARM64EC port changes. Fetch it before enabling a source build.

## Building system images

On amd64, i386, arm, arm64 and riscv64, run the usual configure script and
build the image. Preinstalled, BootCD and LiveCD images all include
BasicRender. No graphics option or first-boot download is required.
The ordinary build needs network access to populate its cache. It uses
the Mesa feed for Vulkan headers and skips building LLVM for BasicRender.
On Windows, install Git for Windows so `configure.cmd` can fetch missing
headers, or run `scripts/feeds update mesa` from a POSIX shell first.

CMake downloads the [BasicRender 26.2.2-1 archives](https://github.com/LiberNT/LiberNT/releases/tag/basicrender-26.2.2-1)
and checks the SHA-256 values pinned in `mesa-llvmpipe-payload.cmake`.
Each ABI has one `mesa_swcore.dll` shared by four drivers.

| Driver | API |
| --- | --- |
| `softgpud3d.dll` | Direct3D 10 and 11 |
| `softgpud3d12.dll` | Direct3D 12 |
| `mesa_llvmpipe.dll` | Desktop OpenGL and WGL |
| `vulkan_lvp.dll` | Vulkan via Lavapipe |

The archive also supplies `lvp_icd.json` and licenses. LiberNT builds
`vulkan-1.dll`. WoW64 images use the same release's i386 archive in
SysWOW64, with independent validation, registration and code integrity
catalogue entries. The arm64 archive contains ARM64X drivers for native
and emulated x64 applications. The legacy LLVMpipe archives lack the
required `swcore-v1` layout.

### Testing another release

Use Mesa's `softgpu_prefab` target with a single `MESA_PREFAB_RELEASE`
for every ABI. The `basicrender-<release>` tag in `LiberNT/LiberNT` holds
`libernt-basicrender-<release>-<arch>.zip` for each architecture.

To override the pins, pass `-DBASICRENDER_RELEASE=<release>` and
`-DBASICRENDER_SHA256_<arch>=<sha256>` for the native architecture.
With WoW64 enabled also supply `-DBASICRENDER_SHA256_i386=<sha256>`.
Both manifests must identify the selected release. Clear these overrides
before switching to local archives or a source build.

### Local archives

Pass `-DMESA_LLVMPIPE_PAYLOAD=/absolute/path/to/native.zip` for the native
`swcore-v1` archive. With WoW64 enabled, also specify
`-DMESA_LLVMPIPE_WOW64_PAYLOAD=/absolute/path/to/i386.zip`.
The build rejects an incomplete pair. Neither archive enables an
instruction translator.

For ARM64 with `ENABLE_FEX_ARM64EC=ON`, use an `arm64` shared package
produced with `MESA_ARM64EC_BUILD_DIR` (see Mesa's `cmake/README.md`).
The installer input check requires ARM64X metadata and the AMD64 machine
relocation in the core and each entry DLL. A native-only ARM64 package
is suitable only with the emulator option off. Native and x64 applications
use the same five System32 files; x86 applications still need the separate
i386 package in SysWOW64. Neither ZIP supplies the Vulkan loader.

### Installed systems with older payloads

The old MSI and the new ZIP are not an upgrade pair. For pre-release systems
with a legacy LiberNT LLVMpipe MSI, back up user data and perform a clean
installation. An in-place upgrade can leave Windows Installer able to repair
or remove files and registry values now owned by the system. Do not repair
or uninstall the old package on top of the new drivers.

Before upgrading, run this optional read-only check in an administrator
command prompt on the **old** installation, not on the build host:

```bat
cscript //nologo //E:JScript check_basicrender.js
```

The script is in `sdk/tools` and is not installed in the image. It queries
Windows Installer for the historical AMD64, ARM64 and RISC-V64 UpgradeCodes.
Exit code 2 means a legacy registration was found, 1 means the check failed
and 0 means none was reported. A negative result does not certify an upgrade:
damaged or inaccessible registrations can be missed. The script does not
remove anything and is not a required step for clean installations.

### From source

Use llvm-mingw Clang and a Mesa feed containing `cmake/softgpu-sdk.cmake`. The hardware Gallium
ICD is independent of the BasicRender build. Clear the release and ZIP overrides
when switching an existing build directory to source:

```sh
cmake -S . -B output-Clang-arm64-debug -UBASICRENDER_RELEASE \
  -DMESA_LLVMPIPE_FROM_SOURCE=ON -UMESA_LLVMPIPE_PAYLOAD -UMESA_LLVMPIPE_WOW64_PAYLOAD
cmake --build output-Clang-arm64-debug --target mesa-llvmpipe
```

`MESA_SOFTGPU_D3D=ON` on AMD64 or ARM64 selects the same full build.
WoW64 builds its own i386 package unless a local i386 archive is supplied.
With FEX, the ARM64 build includes an ARM64EC build for ARM64X packaging.
Mesa and LLVM inherit the invoking build's `-jN` / `--parallel N` at runtime;
`CMAKE_BUILD_PARALLEL_LEVEL` is also supported. There is no separate fixed Mesa
job limit. The first build needs
network access and several GB of free space. Required host tools are CMake 3.24+,
Ninja, Bison 2.7+, Flex, glslangValidator, Python with Mako, packaging and
PyYAML, and llvm-mingw.
Prebuilt BasicRender packages do not require these generator tools.
`MESA_BISON`, `MESA_FLEX`, and `MESA_PYTHON` select host generator tools.

CMake builds static Windows LLVM **22.1.8** from its official, SHA-256-pinned
source archive, including the native TableGen tools needed for cross builds.
Mesa supplies Vulkan headers. Microsoft DirectX-Headers **1.619.1** supplies
the build-only Windows WSI declarations. `MESA_DIRECTX_HEADERS_ROOT` can
point to a matching extracted source tree with its licence.
Host LLVM libraries must
not be substituted for Windows libraries. A matching existing static Windows
LLVM installation can be supplied with `MESA_LLVM_ROOT` and its
`MESA_LLVM_LICENSE_FILE`. The corresponding secondary ABI options use
`MESA_I386_` and `MESA_ARM64EC_` instead of the `MESA_` prefix.
Alternatively, `MESA_LLVM_SOURCE_ROOT` can reuse an already extracted LLVM
22.1.8 source tree across architectures, retaining separate target build and
install directories. Do not extract or update that shared source while a
consumer is building it.

The source target runs `softgpu_prefab` under
`submodules/mesa-llvmpipe/softgpu-build`. Its `libernt-basicrender-source-<arch>.zip`
is a build intermediate, not a release. Both routes validate and stage the
same files, register `mesa_llvmpipe.dll` for BasicRender and `MSOGL`, and
include the drivers in the system code integrity catalogue.

## Earlier standalone ICD tests

Building/packaging the DLL does **not** prove that ReactOS discovers the ICD or
that an application renders correctly. A focused ARM64 ReactOS QEMU probe on
2026-09-15 loaded the packaged Vulkan loader, resolved the machine-registered
manifest to `X:\reactos\System32\lvp_icd.json`, created an instance, and
enumerated one CPU device: `llvmpipe (LLVM 22.1.8, 128 bits)`, Vulkan 1.4.354.
That proves loader/ICD initialization and device enumeration, not surface or
rendering behavior. Native comparison and application rendering remain
separate work. A second focused probe against the final LiveCD forced
`GALLIUM_DRIVER=llvmpipe`, loaded the registered `mesa_gallium.dll`, reported
OpenGL 4.6 / Mesa 26.2.2 with LLVM 22.1.8, rendered and read back the expected
green pixel, and completed 17 checks with no failures. That proves the installed
ARM64 LLVMpipe WGL path, not VC4 or V3D hardware rendering. No browser arguments
or environment workarounds are installed by this integration.

## Historical runtime validation

The results below predate the native CMake conversion and do not establish
runtime equivalence for the new build. See `mesa/cmake/README.md` for its
build validation.

AMD64 and ARM64 CMake configuration and menuconfig option checks passed.
Both architectures' LLVM dependencies, the former `mesadrv.dll`, and license bundles built
successfully from `ros-dev` commit `94fe6bf842ad179af1a49d7a3ac391e1e382077a`.
These results apply to that recorded revision; later source changes need
separate validation.
The same WGL probe completed 22 checks without failures with these drivers on
native Windows 11 ARM64 (10.0.26100.1742) and ReactOS AMD64 with the software-ICD
loader change. Both reported Mesa 26.2.2 / LLVM 22.1.8 / OpenGL 4.6, rendered
the expected green pixel, and completed buffer swap.

The generated AMD64 registry includes the MSOGL entries. Full main-tree boot
image packaging was unverified in that historical test. It used a separately
packaged test image and a diagnostic DLL alias, not today's consolidated
`mesa_gallium.dll` installation path. The focused ARM64 LLVMpipe result above
supersedes that limitation for the CPU path only.

An additional ReactOS `wglMakeCurrent` correction rebinds an already-current
context when its destination DC changes. A paired 103-check presentation and
rebinding probe passes on native Windows and the corrected AMD64 test image;
the uncorrected image fails ten checks. In the recorded browser run,
Ladybird's original Qt graphics binaries visibly rendered
`https://example.com` without renderer arguments. This does not establish
full browser or video compatibility. The option remains disabled by default
pending broader validation.
