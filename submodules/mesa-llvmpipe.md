<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- SPDX-FileCopyrightText: 2026 Ahmed ARIF -->

# Modern Mesa in the ReactOS build

Fetch the vendored `submodules/mesa` source with `scripts/feeds update mesa`,
using the entry in `feeds.conf` or `feeds.conf.default`. Its upstream base is
Mesa **26.2.2**, commit `3281a69a8bfd9f997e91c15ed0e6290cae12dd32`, released
2026-09-02.
The original upstream is https://gitlab.freedesktop.org/mesa/mesa.git.
Mesa's licenses and authorship are unchanged. This integration note's GPL
notice does not relicense Mesa or LLVM.

The source feed contains the Windows WGL, Raspberry Pi VC4/V3D D3DKMT and
ARM64EC port changes. Fetch it before enabling a source build.

## Enable and build

In menuconfig, choose **System components and compatibility -> Graphics
stack -> Modern Mesa LLVMpipe OpenGL and Lavapipe Vulkan**.
It defaults off.
The common CMake option is `ENABLE_MESA_LLVMPIPE`; both configure frontends
consume it. Current build support is llvm-mingw Clang, AMD64 or native ARM64.

### Release payload (default)

`ENABLE_MESA_LLVMPIPE=ON` alone builds nothing from LLVM or Mesa. Configure
downloads `libernt-mesa-llvmpipe-<release>-<arch>.zip` from the
`mesa-llvmpipe-<release>` LiberNT GitHub release, verifies the SHA-256 pinned in
`submodules/mesa-llvmpipe-payload.cmake`, and packages:

- `mesa_gallium.dll`: BasicRender's WGL ICD. The ZIP calls it
  `mesa_llvmpipe.dll`. If the source build already supplies
  `mesa_gallium.dll`, the image keeps that driver instead. On ARM64 the
  prebuilt ICD is an ARM64X image that also serves emulated x64 applications.
- `vulkan_lvp.dll` and `lvp_icd.json`: the Lavapipe Vulkan ICD and manifest.
  BasicRender supplies the driver registration.
- `softgpud3d.dll` and `softgpud3d12.dll`: the Direct3D 10/11 and Direct3D 12
  user-mode drivers of the Microsoft Basic Render adapter, on LLVMpipe and
  Lavapipe. The adapter's registration names them; without them, Direct3D
  devices on Basic Render and WARP are refused.
- The Mesa, LLVM and DirectX-Headers licenses in
  `reactos/3rdParty/mesa-llvmpipe-licenses.zip`.

Amd64 and arm64 Clang builds package `softgpud3d.dll` and the licenses by
default (`SOFTGPU_D3D_PAYLOAD`), with or without `ENABLE_MESA_LLVMPIPE`: the
desktop compositor draws with Direct3D 11. `softgpud3d12.dll` is packaged only
with `ENABLE_MESA_LLVMPIPE` or `MESA_SOFTGPU_D3D`; other images get it from the
optional package below. `MESA_SOFTGPU_D3D=ON` or
`MESA_LLVMPIPE_FROM_SOURCE=ON` builds both from source instead. When the Mesa
feed is not checked out, or `MESA_GALLIUM_FROM_SOURCE` is off and only
`MESA_LLVMPIPE_FROM_SOURCE` is on, nothing builds them and the payload is kept.

`MESA_LLVMPIPE_PAYLOAD=<zip>`
uses a local payload instead of the download. `sdk/tools/mesa_llvmpipe_payload.py`
builds a payload from the vendored Mesa source and static Windows LLVM
installations; publish a new release name and update the pinned hashes when
Mesa or LLVM changes.

### Installed systems

Newly generated MSIs install the prebuilt WGL ICD as `mesa_gallium.dll`
and leave the operating system's BasicRender registrations intact. The
installer checks `mesa_gallium.dll`, `softgpud3d.dll` and
`softgpud3d12.dll` independently.
It preserves existing image drivers and installs missing drivers. Both
Direct3D files retain the component IDs used by older packages that
shipped `mesa_llvmpipe.dll`. AppSearch checks those same IDs before
the old product is removed.
Restart after installation.

Run the package checker from the repository root with Python and CMake
to verify the image layout, driver registration and generated installer.

```console
python sdk/tools/check_mesa_llvmpipe.py --root .
```

On Windows, check a newly built AMD64 MSI containing all three drivers
from the repository root with 64-bit Python. The test runs Windows Installer
AppSearch in temporary directories for all eight combinations of existing
drivers. It does not install the package.

```console
python sdk/tools/check_mesa_llvmpipe.py --root . --windows-msi path/to/package.msi
```

To compare actual MSI tables with `msiinfo`, use two packages of the same
architecture containing both Direct3D drivers. Build the first with the
old ICD filename and the second with the new filename.

```console
python sdk/tools/check_mesa_llvmpipe.py --root . --upgrade-msis old.msi new.msi
```

For lifecycle testing, use disposable guests and two revisions with distinct
file contents. Start one guest with only the OpenGL and D3D11 files and
another with none of the three. Compare hashes after install, upgrade and
removal. Image files must stay unchanged. Missing files must match each
installed revision and disappear after removal. Repeat the clean case
starting with the old package. The upgrade must replace `mesa_llvmpipe.dll`
with `mesa_gallium.dll` and update both Direct3D files.

To verify the guest files, capture a separate `sha256sum` manifest before
installation and after each step. Restart the guest after each installer
action before collecting hashes so that pending replacements take effect
and the next action runs with the desktop drivers loaded.
Include only the files present among
`mesa_llvmpipe.dll`, `mesa_gallium.dll`, `softgpud3d.dll` and
`softgpud3d12.dll` in System32. Use an empty file when none are present.
Pass the original payload ZIPs and the four manifests in order. Use
`current` instead of `legacy` for the two new-to-new controls.

```console
python sdk/tools/check_mesa_llvmpipe.py --root . --lifecycle legacy first.zip next.zip before installed upgraded removed
```

Setup still pins previously published MSIs with the old
filename. Update the release pins, hashes and Setup detection together when
publishing the new packages.

On QEMU standard VGA, the package restored Direct3D 10 and 11 device creation
on an image without the Vulkan loader. After building and installing a
separate AMD64 image with the loader, the Mesa 26.2.2-2 MSI and a restart
enabled both default and WARP Direct3D 12 device creation through Lavapipe.

For a source-built image, run `scripts/feeds update mesa` before configuring
the build to include `vulkan-1.dll`. If CMake prints that the Mesa feed is
missing, fetch the feed, reconfigure and rebuild the image. The optional
MSI supplies the Vulkan driver and manifest. The image supplies the loader.

### From source

`MESA_LLVMPIPE_FROM_SOURCE=ON` keeps the previous integration described below:
it requires `MESA_GALLIUM_FROM_SOURCE` and builds LLVM and LLVMpipe into
`mesa_gallium.dll`. For an already configured, compatible build directory:

```sh
cmake -S . -B output-Clang-arm64-debug -DENABLE_MESA_LLVMPIPE=ON -DMESA_LLVMPIPE_FROM_SOURCE=ON
cmake --build output-Clang-arm64-debug --target mesa-llvmpipe
```

The same option on an AMD64 tree builds AMD64, not the host architecture.
Mesa and LLVM inherit the invoking build's `-jN` / `--parallel N` at runtime;
`CMAKE_BUILD_PARALLEL_LEVEL` is also supported. There is no separate fixed Mesa
job limit. The first build needs
network access and several GB of free space. Required host tools are CMake 3.24+,
Ninja, Bison 2.7+, Flex, Python with Mako, packaging and PyYAML, and llvm-mingw.
Disabled builds do not probe these optional dependencies or download LLVM.
`MESA_BISON`, `MESA_FLEX`, and `MESA_PYTHON` select host generator tools.
AMD64 and native ARM64 OpenGL and Lavapipe use one CMake Mesa sub-build. The
ReactOS build does not invoke Mesa's alternative build-system files.

CMake builds static Windows LLVM **22.1.8** from its official, SHA-256-pinned
source archive, including the native TableGen tools needed for cross builds.
The Vulkan loader and header archives are likewise pinned to Khronos release
**1.4.354**, matching Mesa's Vulkan headers. Microsoft DirectX-Headers
**1.619.1** supplies the build-only Windows WSI declarations.
Both Mesa DLLs use that target LLVM installation. Host LLVM libraries must
not be substituted for Windows libraries. A matching existing static Windows
LLVM installation can be supplied with `MESA_LLVM_ROOT` and its
`MESA_LLVM_LICENSE_FILE`.
Alternatively, `MESA_LLVM_SOURCE_ROOT` can reuse an already extracted LLVM
22.1.8 source tree across architectures, retaining separate target build and
install directories. Do not extract or update that shared source while a
consumer is building it.

Compiler caches are disabled for the external builds. LLVM, the Vulkan loader,
and their downloaded dependencies live under the selected build tree's
`submodules/mesa-llvmpipe/`. WGL and Lavapipe are compiled together under
`dll/opengl/mesa_gallium/mesa-source/cmake-build`, sharing generated sources and
common static libraries. The vendored Mesa source is not copied, patched, or
updated by CMake, and dependency fallbacks are disabled.

## Outputs and boundaries

- `dll/opengl/mesa_gallium/mesa-icd/mesa_gallium.dll`: the single WGL ICD.
  On native ARM64 it contains V3D, VC4, and LLVMpipe with static LLVM, in that
  default order. Thus Raspberry Pi hardware is tried first and LLVMpipe is the
  CPU fallback. `GALLIUM_DRIVER=llvmpipe` forces the CPU driver. Softpipe is
  not compiled into this optional ARM64 configuration.
- `vulkan_lvp.dll` and `lvp_icd.json`: Mesa Lavapipe's software Vulkan ICD
  and loader manifest, packaged in `reactos/system32`.
- `vulkan-1.dll`: Khronos Vulkan Loader 1.4.354, packaged in
  `reactos/system32`. The small ReactOS adaptation expands environment strings
  in machine-wide ICD registry value names, allowing an image-independent
  `%SystemRoot%` path.
- `mesa-licenses.zip`: Mesa, LLVM, Vulkan-Headers, Vulkan-Loader and
  DirectX-Headers licensing, packaged under
  `reactos/3rdParty`.
- No Mesa replacement `opengl32.dll` or D3D12 backend is built by this target.
  Existing ReactOS OpenGL and RPi hardware-driver paths remain.
- Enabled image builds register `mesa_gallium.dll` as the `MSOGL` fallback ICD.
  ReactOS tries this only when neither WDDM nor XPDM publishes an ICD; missing
  or unusable registration retains the built-in software fallback.
- Enabled image builds register the Lavapipe manifest in the standard
  machine-wide Vulkan Drivers key and also set `VK_ADD_DRIVER_FILES` for
  non-elevated processes. Both are additive: a later Intel or other vendor
  Vulkan ICD remains visible to the same Khronos loader.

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
