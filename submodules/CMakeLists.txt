include(host-tests/targets.cmake)

set(FEX_ARM64EC_AVAILABLE OFF)
if(ARCH STREQUAL "arm64" AND ENABLE_FEX_ARM64EC)
    include(fex-arm64ec.cmake)
endif()
set(FEX_ARM64EC_AVAILABLE "${FEX_ARM64EC_AVAILABLE}" PARENT_SCOPE)

if(TARGET mesa_gallium AND ENABLE_MESA_LLVMPIPE AND MESA_LLVMPIPE_FROM_SOURCE)
    include(mesa-llvmpipe.cmake)
elseif(ENABLE_MESA_LLVMPIPE AND NOT MESA_LLVMPIPE_FROM_SOURCE)
    include(mesa-llvmpipe-payload.cmake)
endif()

if(ENABLE_LXGPU)
    include(lxgpu.cmake)
endif()
