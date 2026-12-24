# drivers/directx — WDDM DirectX kernel subsystem
#
# Build order matters:
#   1. dxgmms2  (scheduler run queues and VidMm placement; no dxgkrnl dependency)
#   2. dxgkrnl  (imports the typed dxgmms2 boundary)

add_subdirectory(dxgmms2)
add_subdirectory(dxgkrnl)
add_subdirectory(softgpu)   # basic-display fallback WDDM miniport (yields to real drivers, drives dxgkrnl)
set(_softgpu_inf "${CMAKE_CURRENT_SOURCE_DIR}/softgpu/softgpu_root_reg.inf")
if(MESA_SWCORE_BUILTIN)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_softgpu_inf}")
    file(READ "${_softgpu_inf}" _softgpu_registration)
    string(REPLACE "\"OpenGLDriverName\",0x00000000,\"mesa_gallium.dll\""
                   "\"OpenGLDriverName\",0x00000000,\"mesa_llvmpipe.dll\""
                   _softgpu_registration "${_softgpu_registration}")
    if(MESA_SWCORE_WOW64)
        string(REPLACE "\"OpenGLDriverNameWow\",0x00000000,\"mesa_gallium.dll\""
                       "\"OpenGLDriverNameWow\",0x00000000,\"mesa_llvmpipe.dll\""
                       _softgpu_registration "${_softgpu_registration}")
    endif()
    set(_softgpu_inf "${CMAKE_CURRENT_BINARY_DIR}/softgpu_root_reg.inf")
    file(CONFIGURE OUTPUT "${_softgpu_inf}" CONTENT "${_softgpu_registration}" @ONLY NEWLINE_STYLE CRLF)
endif()
add_registry_inf("${_softgpu_inf}")
add_subdirectory(qemuvga)
add_subdirectory(rdpvdd)
if(ARCH STREQUAL "amd64")
    add_subdirectory(hypervvid)
endif()
if(ARCH STREQUAL "amd64" OR ARCH STREQUAL "i386")
    add_subdirectory(hdgfx)
endif()
if(ARCH STREQUAL "arm")
    add_subdirectory(tegradc)  # Tegra 3 display-only WDDM miniport
endif()
if(ARCH STREQUAL "amd64" OR ARCH STREQUAL "loongarch64")
    add_subdirectory(radeon)
elseif(ARCH STREQUAL "arm64" OR ARCH STREQUAL "i386")
    option(RADEON_COMPILE_TEST "Cross-build the Radeon miniport without installing it" OFF)
    if(RADEON_COMPILE_TEST)
        add_subdirectory(radeon EXCLUDE_FROM_ALL)
    endif()
endif()
if((ARCH STREQUAL "arm64") AND APPLE_SILICON_SUPPORT)
    add_subdirectory(appledcp)
    add_subdirectory(appleagx)
endif()
if((ARCH STREQUAL "arm64" OR ARCH STREQUAL "arm") AND RPI3_SUPPORT)
    add_subdirectory(rpi3vc4)  # Raspberry Pi 3 VC4 HVS WDDM2 miniport
endif()
if((ARCH STREQUAL "arm64") AND RPI4_SUPPORT)
    add_subdirectory(rpi4v3d)  # Raspberry Pi 4 (BCM2711 V3D) WDDM2 miniport
endif()
if((ARCH STREQUAL "arm64") AND RPI5_SUPPORT)
    add_subdirectory(rpi5vc4)  # Raspberry Pi 5 (BCM2712 HVS) WDDM2 display-only miniport
endif()
if((ARCH STREQUAL "riscv64") AND SPACEMIT_K1_SUPPORT)
    add_subdirectory(k1xdpu)
endif()
if((ARCH STREQUAL "riscv64") AND SPACEMIT_K1_SUPPORT)
    add_subdirectory(powervr)
endif()
