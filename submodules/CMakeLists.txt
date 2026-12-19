include(host-tests/targets.cmake)

if(CMAKE_C_COMPILER_ID STREQUAL "Clang" AND NOT MSVC AND ARCH MATCHES "^(amd64|i386|arm64|riscv64)$")
    set(_softgpu_sdk_libs
        msvcrtex libucrtbase libmsvcrt libkernel32 libntdll ucrtoldnames libuser32 libgdi32
        libwinspool libshell32 libole32 liboleaut32 uuid libcomdlg32 libadvapi32 libcfgmgr32
        libpsapi libws2_32 libversion libsetupapi libkernelbase libsynchronization)
    if(ARM64EC_RUNTIME)
        list(APPEND _softgpu_sdk_libs chpe)
    elseif(ARCH STREQUAL "arm64")
        list(APPEND _softgpu_sdk_libs setjmp loadconfig)
    endif()
    export_sdk_libraries(softgpu_sdk "${CMAKE_CURRENT_BINARY_DIR}/softgpu-sdk"
        LIBRARIES ${_softgpu_sdk_libs}
        DEPENDS ucrtoldnames_target vkd3d_shader_core)
endif()

set(FEX_ARM64EC_AVAILABLE OFF)
if(ARCH STREQUAL "arm64" AND ENABLE_FEX_ARM64EC)
    include(fex-arm64ec.cmake)
endif()
set(FEX_ARM64EC_AVAILABLE "${FEX_ARM64EC_AVAILABLE}" PARENT_SCOPE)

if(TARGET mesa_gallium_build AND
   ((TARGET mesa_gallium AND ENABLE_MESA_LLVMPIPE AND MESA_LLVMPIPE_FROM_SOURCE) OR MESA_SOFTGPU_D3D))
    include(mesa-llvmpipe.cmake)
endif()
if(ENABLE_LXGPU)
    include(lxgpu.cmake)
endif()

if(ENABLE_WINUI AND NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/winui/dxaml")
    message(FATAL_ERROR "The WinUI 3 source is missing; run scripts/feeds update winui. "
        "Use -DENABLE_WINUI=OFF to disable it explicitly.")
endif()
