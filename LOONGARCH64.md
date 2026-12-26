# Building the LoongArch64 port

Status: in progress. The port is tracked in
[issue #4089](https://github.com/LiberNT/LiberNT/issues/4089), which indexes every
sub-PR. Until the sub-PRs are merged, the complete, buildable tree is the integration
branch `codex/la64-umbrella` of
[YinglanCat/LiberNT-loongarch64](https://github.com/YinglanCat/LiberNT-loongarch64).

This guide tells you which build tools the port needs, where they live, and how to
configure and build the tree on a Linux host.

## Build tooling map

| Piece | Where it lives |
| --- | --- |
| Clang / LLD / LLVM toolchain with LoongArch64 Windows and UEFI object support | [YinglanCat/llvm-project-loongarch64](https://github.com/YinglanCat/llvm-project-loongarch64), branch `main` (its README describes the fork and build) |
| Compiler triple, toolchain file and host-tool discovery (`loongarch64-w64-mingw32-elf`, `loongarch64-unknown-elf`) | PR #4091 (`codex/la64-review-l03-clang-link`): `toolchain-clang.cmake`, `sdk/cmake/clang.cmake`, `sdk/cmake/config.cmake`, `sdk/cmake/CMakeMacros.cmake`, `sdk/cmake/ci.cmake` |
| ELF64 to PE32+ image link pipeline (resources, exports, relocations, delayed imports) | PR #4091: `sdk/cmake/loongarch64_link.py` |
| `loongarch64` build profile and opt-in bootloader/kernel bootstrap profiles | PR #4091: `sdk/cmake/lntconfig/profiles/loongarch64/*`, `sdk/cmake/lntconfig/profiles/profiles.def`; bootstrap profiles are also PR #3822 (included in #4091 until it merges) |
| ELF/PE host tools (`elf2pe`, `def2elf`) and their self-tests | PR #3823 (`codex/la64-review-l01-pe-tools`): `sdk/tools/elf2pe/`, `sdk/tools/def2elf/`, `submodules/host-tests/buildsys/` |
| Machine/register/loader contracts and generated assembler offsets the build consumes | PR #3824 (`codex/la64-review-l02-sdk-abi`): `sdk/include/asm/ksloongarch64.template.h`, `sdk/include/asm/syscalls.inc`, `sdk/include/ndk/loongarch64/*`, `sdk/include/libernt/arc/loongarch64.h`, ... |
| LLVM runtimes recipe for `loongarch64` (`libc++`, `libc++abi`, `libunwind`, compiler-rt builtins) | PR #4091: `sdk/tools/cxx-runtime/build-cxx-runtime.py` (adds the `loongarch64` target) |
| Host tools build changes (`geninc`, `spec2def`, `mkdrvdb`, `widl`, WPP) | PR #4091: `sdk/tools/{geninc,mkdrvdb,spec2def,widl,tools.h}`; PR #3851 (`tools.h`, WPP) |
| Compiler options and header selection fixes for the Clang build | PR #3852 (mbedTLS/CI/SymCrypt defines), #3853 (UCRT headers for C++), #3821 (ELF data imports and linker directives), #3854 (libxslt `.def` link) |

`configure.sh` does not handle `loongarch64` yet (it expects a RosBE install and lists only
the x86/ARM/RISC-V/PowerPC targets); configure the LoongArch64 build with the manual
`cmake` command below. The LLVM fork is separate from the RosBE toolchain used for the
other architectures.

## 1. Build the host toolchain

The compiler is the public LLVM fork:

```sh
git clone https://github.com/YinglanCat/llvm-project-loongarch64.git llvm-project
cmake -S llvm-project/llvm -B llvm-build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DLLVM_ENABLE_PROJECTS='clang;lld' -DLLVM_TARGETS_TO_BUILD=LoongArch \
  -DLLVM_ENABLE_ASSERTIONS=ON
cmake --build llvm-build -j8 --target \
  clang lld llvm-ar llvm-ranlib llvm-strip llvm-objcopy llvm-dlltool \
  llvm-rc llvm-windres llvm-cvtres llvm-mc llvm-readobj llvm-objdump llvm-nm
```

The build needs these tools on `PATH`: `clang`, `clang++`, `ld.lld`, `llvm-ar`,
`llvm-ranlib`, `llvm-strip`, `llvm-objcopy`, `llvm-dlltool`, `llvm-windres`,
`llvm-cvtres`. `llvm-windres` is generated next to `llvm-rc`; build it explicitly —
building only the `llvm-rc` target does not create it. (The fork README also mentions
branch `codex/llvm-22.1.8-libernt` for the Mesa/llvmpipe JIT libraries; the host compiler
and linker are built from `main`.)

## 2. Get the source

Until the sub-PRs of #4089 are merged, use the integration branch:

```sh
git clone -b codex/la64-umbrella https://github.com/YinglanCat/LiberNT-loongarch64.git LiberNT
```

## 3. Configure

```sh
export PATH=/path/to/llvm-build/bin:$PATH
cmake -G Ninja -S LiberNT -B build -DARCH=loongarch64 -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_TOOLCHAIN_FILE=$PWD/LiberNT/toolchain-clang.cmake \
  -DCMAKE_C_COMPILER=/path/to/llvm-build/bin/clang \
  -DCMAKE_CXX_COMPILER=/path/to/llvm-build/bin/clang++
```

`toolchain-clang.cmake` selects the `loongarch64-w64-mingw32-elf` triple and resolves the
LLVM tools from `PATH` (the toolchain root cache variable is not auto-detected for
`loongarch64`; set the compiler paths and `PATH` explicitly as above).

## 4. Build the LoongArch64 LLVM runtimes

```sh
python3 LiberNT/sdk/tools/cxx-runtime/build-cxx-runtime.py \
  --reactos-build build \
  --toolchain /path/to/llvm-build \
  --llvm-source /path/to/llvm-project
```

`--llvm-source` must point at the full llvm-project monorepo checkout (`runtimes/`,
`libcxx/`, `libcxxabi/`, `libunwind/`, `compiler-rt/`). The script builds the `xdk` and
`psdk` targets in the configured build directory first, then builds the runtimes and
installs them to `<build>/loongarch64-cxx-runtime` (the default
`REACTOS_LIBCXX_ROOT`), containing `lib/libc++.a`, `lib/libc++abi.a`,
`lib/libunwind.a`, `lib/windows/libclang_rt.builtins-loongarch64.a` and
`include/c++/v1/__config_site`. Build the tree after this step; the initial configure
only warns while the runtime is missing.

## 5. Build

```sh
ninja -C build -j8 ntoskrnl.exe hal/halloongarch64/hal.dll \
  bootloader/winload.efi base/system/dwm/dwm.exe drivers/bus/pci/pci.sys \
  drivers/directx/dxgkrnl/dxgkrnl.sys \
  drivers/directx/softgpu/BasicDisplay.sys drivers/directx/softgpu/BasicRender.sys
```

These targets were configured and built for `loongarch64` (LLVM/Clang 24 from the fork
above) during the port integration; the individual sub-PRs are still being reviewed.

## 6. Boot the result

Hardware validation target: a Loongson 3A6000 board on the LS7A2000 platform (QA612N0
reference). QEMU `virt -cpu la664` is only used for early privileged-mode experiments.
The boot loader, HAL and drivers for the platform are in the `l05`-`l07` and `b01`-`b05`
PRs listed in #4089.

## Current limits

- No image target (`liberntimg` / `liberntimg`) is documented for `loongarch64` here yet;
  the listed test targets cover the kernel/HAL/loader/DWM/DXGKRNL/softgpu closure.
- The build has not been validated on amd64, i386 or arm64 for the LoongArch64 changes,
  and the 3A6000 hardware run is still in progress.
