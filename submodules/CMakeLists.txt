include(host-tests/targets.cmake)

set(FEX_ARM64EC_AVAILABLE OFF)
if(ARCH STREQUAL "arm64" AND ENABLE_FEX_ARM64EC)
    include(fex-arm64ec.cmake)
endif()
set(FEX_ARM64EC_AVAILABLE "${FEX_ARM64EC_AVAILABLE}" PARENT_SCOPE)

if(TARGET mesa_gallium_build AND
   ((TARGET mesa_gallium AND ENABLE_MESA_LLVMPIPE AND MESA_LLVMPIPE_FROM_SOURCE) OR MESA_SOFTGPU_D3D))
    include(mesa-llvmpipe.cmake)
endif()
if((ENABLE_MESA_LLVMPIPE AND NOT MESA_LLVMPIPE_FROM_SOURCE) OR SOFTGPU_D3D_PAYLOAD)
    include(mesa-llvmpipe-payload.cmake)
endif()

if(ENABLE_LXGPU)
    include(lxgpu.cmake)
endif()

if(ENABLE_WINUI AND NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/winui/dxaml")
    message(FATAL_ERROR "The WinUI 3 source is missing; run scripts/feeds update winui. "
        "Use -DENABLE_WINUI=OFF to disable it explicitly.")
endif()
