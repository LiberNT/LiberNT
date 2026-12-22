# Radeon R600 Mesa feed

Use a clean checkout of [LiberNT/libernt-mesa](https://github.com/LiberNT/libernt-mesa) at
`2830638d42d6efa69d6e893eaef044c49ac7fe21` in `submodules/mesa`.
The first patch carries the LoongArch64 CMake profile from
`7d3f3b1014db5cc8fbdfacd90150dc0b565c2048`. The remaining nine patches
carry R600, Direct3D 10/11 and UVD support. Their filenames retain the
source commit order. The gap at 25 skips the unrelated Gallivm conversion.

Run these commands from the LiberNT source root with a clean Mesa checkout.
The loop stops at the first failed patch.

```sh
(
    set -eu
    test "$(git -C submodules/mesa rev-parse HEAD)" = 2830638d42d6efa69d6e893eaef044c49ac7fe21
    test -z "$(git -C submodules/mesa status --porcelain)"
    for patch in "$PWD"/submodules/patches/radeon-hd6450/*.patch
    do
        git -C submodules/mesa apply "$patch"
    done
)
```

Configure the target with RosBE Clang, a matching C++ runtime and
`-DENABLE_MESA_R600=ON`. To build the driver and user-mode DLL, run
`ninja -C <build> pci radeon radeonkmt mesa_d3d10r600_umd`.
The R600 DLL is staged in `dll/opengl/mesa_gallium/mesa-d3d` under the build directory.

The INF installs on amd64 and LoongArch64. LoongArch64 needs the platform
port in the source tree. For i386 and arm64, add `-DRADEON_COMPILE_TEST=ON`
to build the kernel driver explicitly without registering it in the image.
The i386 user-mode library also supports WoW64.

Check the firmware copy with
`(cd drivers/directx/radeon/fw && sha256sum -c SHA256SUMS)`.
The source revisions and applicable licenses are listed in
[3rd Party Files.txt](../../../media/doc/3rd%20Party%20Files.txt).
