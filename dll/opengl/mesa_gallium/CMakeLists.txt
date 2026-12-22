# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Ahmed ARIF <arif193@gmail.com>

if(NOT CMAKE_C_COMPILER_ID STREQUAL "Clang" OR MSVC)
    message(FATAL_ERROR "The Mesa Gallium source build requires the RosBE Clang toolchain; use MESA_GALLIUM_FROM_SOURCE=OFF for the packaged ICDs.")
endif()

set(MESA_SOURCE_DIR "${REACTOS_SOURCE_DIR}/submodules/mesa")
if(NOT EXISTS "${MESA_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "The vendored Mesa source is missing at ${MESA_SOURCE_DIR}")
endif()
# Parallelism is inherited at build time; discard the old fixed job limit.
unset(MESA_BUILD_JOBS CACHE)
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    set(_mesa_assertions_default OFF)
else()
    set(_mesa_assertions_default ON)
endif()
set(MESA_GALLIUM_ASSERTIONS ${_mesa_assertions_default} CACHE BOOL "Build Mesa with its assertions enabled")

set(_mesa_arch ${ARCH})
set(_mesa_arch_flags)
set(_mesa_features)
set(_mesa_support_targets)
set(_mesa_d3d_umd_name)
if(ARCH STREQUAL "amd64")
    set(_mesa_processor x86_64)
    set(_mesa_triple x86_64-w64-mingw32)
    set(_mesa_arch_flags -mlong-double-64)
elseif(ARCH STREQUAL "i386")
    set(_mesa_processor i386)
    set(_mesa_triple i686-w64-mingw32)
    set(_mesa_arch_flags -mlong-double-64)
    set(_mesa_support_targets vc4kmt zlib)
    set(_mesa_d3d_umd_name rpi5vc4d3d)
elseif(ARCH STREQUAL "arm64")
    set(_mesa_processor aarch64)
    set(_mesa_triple aarch64-w64-mingw32)
    if(ARM64EC_RUNTIME)
        set(_mesa_arch arm64ec)
        set(_mesa_processor arm64ec)
        set(_mesa_triple arm64ec-w64-mingw32)
    else()
        set(_mesa_d3d_umd_name rpi5vc4d3d)
    endif()
    set(_mesa_support_targets rpi3vc4kmt vc4kmt zlib)
elseif(ARCH STREQUAL "arm")
    set(_mesa_processor arm)
    set(_mesa_triple armv7-w64-mingw32)
    set(_mesa_support_targets rpi3vc4kmt vc4kmt zlib)
elseif(ARCH STREQUAL "riscv64")
    set(_mesa_processor riscv64)
    set(_mesa_triple riscv64-w64-mingw32)
    set(_mesa_arch_flags -march=${OARCH} -mabi=lp64 -mcmodel=medany -mno-relax)
    if(RV64X_COMPILER_LAUNCHER)
        # FIXME: the RV64X launcher replaces ccache for this sub-build; ccache would hash the wrapper, not the compiler it runs
        list(APPEND _mesa_arch_flags -mllvm -riscv-rv64x)
        set(_mesa_compiler_launcher
            -DCMAKE_C_COMPILER_LAUNCHER:FILEPATH=${RV64X_COMPILER_LAUNCHER}
            -DCMAKE_CXX_COMPILER_LAUNCHER:FILEPATH=${RV64X_COMPILER_LAUNCHER})
    endif()
    set(_mesa_features -DMESA_IMAGINATION:BOOL=ON)
    set(_mesa_support_targets pvrkmt)
elseif(ARCH STREQUAL "loongarch64")
    set(_mesa_processor loongarch64)
    set(_mesa_triple loongarch64-w64-mingw32)
    set(_mesa_arch_flags -march=${OARCH})
else()
    message(FATAL_ERROR "Mesa Gallium requires an i386, amd64, arm, arm64, riscv64 or loongarch64 target.")
endif()
string(JOIN " " _mesa_arch_flags ${_mesa_arch_flags})

set(_mesa_llvmpipe_from_source OFF)
if(ENABLE_MESA_LLVMPIPE AND MESA_LLVMPIPE_FROM_SOURCE)
    set(_mesa_llvmpipe_from_source ON)
endif()
# The Basic Render Direct3D drivers run on LLVMpipe, with or without the OpenGL ICD
set(_mesa_softgpu_d3d ${_mesa_llvmpipe_from_source})
if(MESA_SOFTGPU_D3D)
    set(_mesa_softgpu_d3d ON)
endif()
set(_mesa_lavapipe_enabled OFF)
set(_mesa_zink_enabled OFF)
if(ARCH MATCHES "^(amd64|arm64|i386|riscv64)$" AND NOT ARM64EC_RUNTIME)
    set(_mesa_lavapipe_enabled ${_mesa_llvmpipe_from_source})
    set(_mesa_zink_enabled ${_mesa_llvmpipe_from_source})
endif()
set(_mesa_d3d12_enabled OFF)
if(MESA_GALLIUM_FROM_SOURCE AND NOT ARCH STREQUAL "i386" AND NOT ARM64EC_RUNTIME AND
   NOT (ARCH STREQUAL "riscv64" AND ENABLE_FELIX86))
    set(_mesa_d3d12_enabled ON)
endif()
set(_mesa_dozen_enabled OFF)
if(_mesa_d3d12_enabled AND _mesa_lavapipe_enabled)
    set(_mesa_dozen_enabled ON)
endif()
set(MESA_LLVM_ROOT "" CACHE PATH "Optional prebuilt Windows static LLVM installation for the selected architecture")
if(MESA_LLVM_ROOT)
    get_filename_component(MESA_LLVM_PREFIX "${MESA_LLVM_ROOT}" ABSOLUTE)
else()
    set(MESA_LLVM_PREFIX "${REACTOS_BINARY_DIR}/submodules/mesa-llvmpipe/llvm-install")
endif()
if(_mesa_r600_enabled)
    list(APPEND _mesa_features -DMESA_R600:BOOL=ON)
    list(APPEND _mesa_support_targets radeonkmt)
endif()
list(APPEND _mesa_features
    -DMESA_LLVMPIPE:BOOL=${_mesa_softgpu_d3d}
    -DMESA_LAVAPIPE:BOOL=${_mesa_lavapipe_enabled}
    -DMESA_ZINK:BOOL=${_mesa_zink_enabled}
    -DMESA_DOZEN:BOOL=${_mesa_dozen_enabled}
    -DMESA_LLVM_ROOT:PATH=${MESA_LLVM_PREFIX})
if(_mesa_lavapipe_enabled)
    list(APPEND _mesa_features
        -DMESA_DIRECTX_HEADERS_ROOT:PATH=${REACTOS_BINARY_DIR}/submodules/mesa-llvmpipe/directx-headers-install)
    find_program(MESA_GLSLANG_VALIDATOR NAMES glslangValidator HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin")
    if(NOT MESA_GLSLANG_VALIDATOR)
        message(FATAL_ERROR "Lavapipe needs glslangValidator to compile its shaders: install glslang-tools (Debian/Ubuntu), glslang (Homebrew) or the Vulkan SDK (Windows), or set MESA_GLSLANG_VALIDATOR to its path.")
    endif()
    list(APPEND _mesa_features -DMESA_GLSLANG_VALIDATOR:FILEPATH=${MESA_GLSLANG_VALIDATOR})
endif()

include("${REACTOS_SOURCE_DIR}/submodules/mesa-cmake.cmake")
execute_process(COMMAND "${MESA_PYTHON}" -c "import mako, packaging, yaml"
    RESULT_VARIABLE _mesa_python_status ERROR_VARIABLE _mesa_python_error)
if(NOT _mesa_python_status EQUAL 0)
    message(FATAL_ERROR "Mesa needs Python mako, packaging and PyYAML modules for ${MESA_PYTHON}: ${_mesa_python_error}")
endif()
include("${REACTOS_SOURCE_DIR}/sdk/cmake/nested-build.cmake")
include(ExternalProject)
if(NOT _mesa_compiler_launcher)
    set(_mesa_compiler_launcher ${REACTOS_NESTED_COMPILER_LAUNCHER})
endif()

set(MESA_WORK_DIR "${CMAKE_CURRENT_BINARY_DIR}/mesa-source")
set(MESA_BINARY_DIR "${MESA_WORK_DIR}/cmake-build")
set(MESA_SDK_LIBDIR "${MESA_WORK_DIR}/reactos-sdk-lib")

set(_mesa_sdk_targets
    msvcrtex libucrtbase libmsvcrt libkernel32 libntdll ucrtoldnames libuser32 libgdi32
    libadvapi32 libole32 liboleaut32 libshell32 uuid libpsapi libws2_32 libversion libsetupapi libkernelbase libsynchronization libwinspool libcomdlg32)
if(ARM64EC_RUNTIME)
    list(APPEND _mesa_sdk_targets chpe)
elseif(ARCH STREQUAL "arm64")
    list(APPEND _mesa_sdk_targets setjmp loadconfig)
endif()
list(APPEND _mesa_support_targets vkd3d_shader_core)
export_sdk_libraries(mesa_reactos_sdk_libs "${MESA_SDK_LIBDIR}"
    LIBRARIES ${_mesa_sdk_targets}
    DEPENDS ${_mesa_sdk_targets} ucrtoldnames_target ${_mesa_support_targets})

set(_mesa_assertions ${MESA_GALLIUM_ASSERTIONS})

set(MESA_WGL_DLL "${MESA_BINARY_DIR}/src/gallium/targets/wgl/mesa_gallium.dll")
set(_mesa_build_targets)
set(_mesa_build_byproducts)
if(MESA_GALLIUM_FROM_SOURCE OR _mesa_r600_enabled)
    list(APPEND _mesa_build_targets mesa_gallium)
    list(APPEND _mesa_build_byproducts "${MESA_WGL_DLL}")
endif()
if(_mesa_r600_enabled)
    set(MESA_D3D10R600_DLL "${MESA_BINARY_DIR}/src/gallium/targets/d3d10umd/d3d10r600.dll")
    list(APPEND _mesa_build_targets d3d10r600)
    list(APPEND _mesa_build_byproducts "${MESA_D3D10R600_DLL}")
endif()
if(_mesa_softgpu_d3d)
    set(MESA_SOFTGPU_D3D_DLL "${MESA_BINARY_DIR}/src/gallium/targets/d3d10umd/softgpud3d.dll")
    set(MESA_SOFTGPU_D3D12_DLL "${MESA_BINARY_DIR}/src/gallium/targets/d3d12umd/softgpud3d12.dll")
    list(APPEND _mesa_build_targets softgpud3d softgpud3d12)
    list(APPEND _mesa_build_byproducts "${MESA_SOFTGPU_D3D_DLL}" "${MESA_SOFTGPU_D3D12_DLL}")
endif()
if(_mesa_d3d_umd_name AND NOT MESA_GALLIUM_FROM_SOURCE)
    set(_mesa_d3d_umd_name)
endif()
if(_mesa_d3d_umd_name)
    set(MESA_D3D_UMD_DLL "${MESA_BINARY_DIR}/src/gallium/targets/d3d10umd/${_mesa_d3d_umd_name}.dll")
    list(APPEND _mesa_build_byproducts "${MESA_D3D_UMD_DLL}")
    list(APPEND _mesa_build_targets mesa_d3d)
endif()
if(_mesa_zink_enabled)
    set(MESA_D3D10ZINK_DLL "${MESA_BINARY_DIR}/src/gallium/targets/d3d10umd/d3d10zink.dll")
    list(APPEND _mesa_build_targets d3d10zink)
    list(APPEND _mesa_build_byproducts "${MESA_D3D10ZINK_DLL}")
endif()
if(_mesa_d3d12_enabled)
    set(MESA_D3D10D3D12_DLL "${MESA_BINARY_DIR}/src/gallium/targets/d3d10umd/d3d10d3d12.dll")
    list(APPEND _mesa_build_targets d3d10d3d12)
    list(APPEND _mesa_build_byproducts "${MESA_D3D10D3D12_DLL}")
endif()
if(_mesa_dozen_enabled)
    set(MESA_DOZEN_DLL "${MESA_BINARY_DIR}/src/microsoft/vulkan/vulkan_dzn.dll")
    set(MESA_DOZEN_MANIFEST "${MESA_BINARY_DIR}/src/microsoft/vulkan/dzn_icd.json")
    list(APPEND _mesa_build_targets vulkan_dzn dzn_icd)
    list(APPEND _mesa_build_byproducts "${MESA_DOZEN_DLL}" "${MESA_DOZEN_MANIFEST}")
endif()
if(ARCH STREQUAL "riscv64")
    set(MESA_PVR_DLL "${MESA_BINARY_DIR}/src/imagination/vulkan/vulkan_powervr_mesa.dll")
    set(MESA_PVR_MANIFEST "${MESA_BINARY_DIR}/src/imagination/vulkan/powervr_mesa_icd.json")
    list(APPEND _mesa_build_targets vulkan_powervr_mesa powervr_icd)
    list(APPEND _mesa_build_byproducts "${MESA_PVR_DLL}" "${MESA_PVR_MANIFEST}")
endif()
if(_mesa_lavapipe_enabled)
    list(APPEND _mesa_build_targets vulkan_lvp lvp_icd)
    list(APPEND _mesa_build_byproducts
        "${MESA_BINARY_DIR}/src/gallium/targets/lavapipe/vulkan_lvp.dll"
        "${MESA_BINARY_DIR}/src/gallium/targets/lavapipe/lvp_icd.json")
endif()

# OpenGL through a native D3D12 driver, for a GPU whose driver package ships no OpenGL ICD.
# TODO: x86 and x64 applications stay on software OpenGL until the ARM64EC runtime builds this driver.
# TODO: the RV64X OpenGL host links the WGL object without kernel32, so it cannot take this driver yet.
if(_mesa_d3d12_enabled)
    list(APPEND _mesa_features -DMESA_D3D12:BOOL=ON)
    if(NOT _mesa_lavapipe_enabled)
        set(MESA_DIRECTX_HEADERS_ROOT "${MESA_WORK_DIR}/directx-headers-install")
        ExternalProject_Add(mesa_directx_headers
            EXCLUDE_FROM_ALL TRUE
            PREFIX "${MESA_WORK_DIR}/directx-headers-prefix"
            URL https://github.com/microsoft/DirectX-Headers/archive/refs/tags/v1.619.1.tar.gz
            URL_HASH SHA256=6193774904c940eebb9b0c51b816b93dd776cfeb25a951f0f4a58f22387e5008
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE
            CONFIGURE_COMMAND ""
            BUILD_COMMAND ""
            INSTALL_COMMAND ${CMAKE_COMMAND} -E copy_directory <SOURCE_DIR>/include "${MESA_DIRECTX_HEADERS_ROOT}/include"
            BUILD_BYPRODUCTS
                "${MESA_DIRECTX_HEADERS_ROOT}/include/directx/d3d12.h"
                "${MESA_DIRECTX_HEADERS_ROOT}/include/dxguids/dxguids.h")
        list(APPEND _mesa_features -DMESA_DIRECTX_HEADERS_ROOT:PATH=${MESA_DIRECTX_HEADERS_ROOT})
        set(_mesa_d3d12_headers_target mesa_directx_headers)
    endif()
else()
    list(APPEND _mesa_features -DMESA_D3D12:BOOL=OFF)
endif()

# OpenGL on the Apple GPU, over the appleagx render node. Its OpenCL shader libraries are
# precompiled by a build-machine Mesa (mesa_clc, asahi_clc).
set(MESA_ASAHI_PRECOMPILED_DIR "${REACTOS_BINARY_DIR}/submodules/mesa-host-clc" CACHE PATH
    "Build-machine Mesa tree holding the precompiled Apple shader libraries")
if(ARCH STREQUAL "arm64" AND APPLE_SILICON_SUPPORT AND NOT ARM64EC_RUNTIME AND
   EXISTS "${MESA_ASAHI_PRECOMPILED_DIR}/src/asahi/lib/libagx_shaders.c")
    list(APPEND _mesa_features -DMESA_ASAHI:BOOL=ON -DMESA_ASAHI_PRECOMPILED_DIR:PATH=${MESA_ASAHI_PRECOMPILED_DIR})
else()
    list(APPEND _mesa_features -DMESA_ASAHI:BOOL=OFF)
endif()

ExternalProject_Add(mesa_gallium_build
    EXCLUDE_FROM_ALL TRUE
    PREFIX "${MESA_WORK_DIR}/cmake-prefix"
    SOURCE_DIR "${MESA_SOURCE_DIR}"
    BINARY_DIR "${MESA_BINARY_DIR}"
    DOWNLOAD_COMMAND ""
    UPDATE_COMMAND ""
    PATCH_COMMAND ""
    CMAKE_GENERATOR Ninja
    CMAKE_ARGS
        ${MESA_CMAKE_ARGS}
        -DREACTOS_SDK_ARCH:STRING=${_mesa_processor}
        -DREACTOS_SDK_TRIPLE:STRING=${_mesa_triple}
        "-DREACTOS_SDK_ARCH_FLAGS:STRING=${_mesa_arch_flags}"
        -DREACTOS_SDK_SOURCE_DIR:PATH=${REACTOS_SOURCE_DIR}
        -DREACTOS_SDK_BUILD_DIR:PATH=${REACTOS_BINARY_DIR}
        -DREACTOS_SDK_LIBDIR:PATH=${MESA_SDK_LIBDIR}
        -DREACTOS_SDK_CXX_RUNTIME:PATH=${REACTOS_LIBCXX_ROOT}
        -DMESA_LIBERNT_SOURCE_DIR:PATH=${REACTOS_SOURCE_DIR}
        -DMESA_LIBERNT_BUILD_DIR:PATH=${REACTOS_BINARY_DIR}
        -DMESA_ARCH:STRING=${_mesa_arch}
        -DMESA_WGL_DLL_NAME:STRING=mesa_gallium
        -DMESA_ASSERTIONS:BOOL=${_mesa_assertions}
        ${_mesa_compiler_launcher}
        ${_mesa_features}
    BUILD_COMMAND ${MESA_NINJA} -C <BINARY_DIR> -t recompact
        COMMAND ${REACTOS_NESTED_BUILD} <BINARY_DIR> --target ${_mesa_build_targets}
    BUILD_ALWAYS TRUE
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS ${_mesa_build_byproducts}
    USES_TERMINAL_CONFIGURE TRUE
    USES_TERMINAL_BUILD TRUE)
ExternalProject_Add_StepDependencies(mesa_gallium_build configure mesa_reactos_sdk_libs)
if(_mesa_d3d12_headers_target)
    ExternalProject_Add_StepDependencies(mesa_gallium_build configure ${_mesa_d3d12_headers_target})
endif()
if(_mesa_softgpu_d3d)
    # These producers are declared later under submodules/. Attach them here,
    # where ExternalProject's configure-step custom command is scoped.
    set(_mesa_configure_dependencies)
    if(_mesa_lavapipe_enabled)
        list(APPEND _mesa_configure_dependencies directx-headers-build)
    endif()
    if(NOT MESA_LLVM_ROOT)
        list(APPEND _mesa_configure_dependencies mesa-llvm)
    endif()
    if(_mesa_configure_dependencies)
        ExternalProject_Add_StepDependencies(mesa_gallium_build configure
            ${_mesa_configure_dependencies})
    endif()
endif()

if(ARCH STREQUAL "riscv64" AND ENABLE_FELIX86)
    set(MESA_HOST_BINARY_DIR "${MESA_WORK_DIR}/host-build")
    ExternalProject_Add(mesa_host_build
        EXCLUDE_FROM_ALL TRUE
        PREFIX "${MESA_WORK_DIR}/host-prefix"
        SOURCE_DIR "${MESA_SOURCE_DIR}"
        BINARY_DIR "${MESA_HOST_BINARY_DIR}"
        DOWNLOAD_COMMAND ""
        UPDATE_COMMAND ""
        PATCH_COMMAND ""
        CMAKE_GENERATOR Ninja
        CMAKE_ARGS
            ${MESA_CMAKE_ARGS}
            -DREACTOS_SDK_ARCH:STRING=${_mesa_processor}
            -DREACTOS_SDK_TRIPLE:STRING=${_mesa_triple}
            "-DREACTOS_SDK_ARCH_FLAGS:STRING=${_mesa_arch_flags}"
            -DREACTOS_SDK_SOURCE_DIR:PATH=${REACTOS_SOURCE_DIR}
            -DREACTOS_SDK_BUILD_DIR:PATH=${REACTOS_BINARY_DIR}
            -DREACTOS_SDK_LIBDIR:PATH=${MESA_SDK_LIBDIR}
            -DREACTOS_SDK_CXX_RUNTIME:PATH=${REACTOS_LIBCXX_ROOT}
            -DMESA_LIBERNT_SOURCE_DIR:PATH=${REACTOS_SOURCE_DIR}
            -DMESA_LIBERNT_BUILD_DIR:PATH=${REACTOS_BINARY_DIR}
            -DMESA_ARCH:STRING=${_mesa_arch}
            -DMESA_WGL_DLL_NAME:STRING=mesa_gallium
            -DMESA_ASSERTIONS:BOOL=${_mesa_assertions}
            ${_mesa_compiler_launcher}
            -DMESA_LLVMPIPE:BOOL=OFF
            -DMESA_LAVAPIPE:BOOL=OFF
            -DMESA_IMAGINATION:BOOL=OFF
            -DMESA_ZINK:BOOL=ON
            -DMESA_D3D12:BOOL=OFF
            -DMESA_DOZEN:BOOL=OFF
            -DMESA_ASAHI:BOOL=OFF
        BUILD_COMMAND ${MESA_NINJA} -C <BINARY_DIR> -t recompact
            COMMAND ${REACTOS_NESTED_BUILD} <BINARY_DIR> --target mesa_gallium
        BUILD_ALWAYS TRUE
        INSTALL_COMMAND ""
        USES_TERMINAL_CONFIGURE TRUE
        USES_TERMINAL_BUILD TRUE)
    ExternalProject_Add_StepDependencies(mesa_host_build configure mesa_reactos_sdk_libs)
endif()

function(mesa_stage_dll _target _dll _stage_dir)
    set(_optional OPTIONAL)
    if("${ARGN}" STREQUAL "REQUIRED")
        set(_optional)
    endif()
    get_filename_component(_name "${_dll}" NAME)
    set(_stage "${_stage_dir}/${_name}")
    set(_source "$<IF:$<BOOL:$<TARGET_PROPERTY:${_target},ARM64X_FILE>>,$<TARGET_PROPERTY:${_target},ARM64X_FILE>,${_dll}>")
    add_custom_command(
        OUTPUT "${_stage}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${_stage_dir}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_source}" "${_stage}"
        COMMAND ${CMAKE_STRIP} --strip-debug "${_stage}"
        COMMAND native-symz "${_stage}"
        DEPENDS mesa_gallium_build "${_source}"
        VERBATIM)
    add_custom_target(${_target} DEPENDS "${_stage}")
    add_cd_file(FILE "${_stage}" TARGET ${_target} DESTINATION reactos/system32 ${_optional} FOR all)
    add_dependencies(submodules ${_target})
    if(_optional)
        set_property(GLOBAL APPEND PROPERTY CI_SYSTEM_OPTIONAL_FILES "${_stage}")
    else()
        set_property(GLOBAL APPEND PROPERTY CI_SYSTEM_FILES "${_stage}")
    endif()
    set(_mesa_stage "${_stage}" PARENT_SCOPE)
endfunction()

if(MESA_GALLIUM_FROM_SOURCE OR _mesa_r600_enabled)
    mesa_stage_dll(mesa_gallium "${MESA_WGL_DLL}" "${CMAKE_CURRENT_BINARY_DIR}/mesa-icd" REQUIRED)
    if(NOT _mesa_lavapipe_enabled)
        add_optional_registry_inf(INF mesa-gallium.inf REQUIRES "${_mesa_stage}")
    endif()
endif()
if(_mesa_r600_enabled)
    mesa_stage_dll(mesa_d3d10r600_umd "${MESA_D3D10R600_DLL}" "${CMAKE_CURRENT_BINARY_DIR}/mesa-d3d" REQUIRED)
    add_dependencies(mesa_gallium mesa_d3d10r600_umd)
endif()
if(_mesa_softgpu_d3d)
    mesa_stage_dll(mesa_softgpud3d_umd "${MESA_SOFTGPU_D3D_DLL}" "${CMAKE_CURRENT_BINARY_DIR}/mesa-d3d" REQUIRED)
    mesa_stage_dll(mesa_softgpud3d12_umd "${MESA_SOFTGPU_D3D12_DLL}" "${CMAKE_CURRENT_BINARY_DIR}/mesa-d3d" REQUIRED)
    if(TARGET mesa_gallium)
        add_dependencies(mesa_gallium mesa_softgpud3d_umd mesa_softgpud3d12_umd)
    endif()
    # TODO: 32-bit applications have no WARP device unless the WoW64 build carries the OpenGL ICD as well
endif()
if(_mesa_d3d_umd_name)
    mesa_stage_dll(mesa_d3d_umd "${MESA_D3D_UMD_DLL}" "${CMAKE_CURRENT_BINARY_DIR}/mesa-d3d")
    add_dependencies(mesa_gallium mesa_d3d_umd)
endif()
if(_mesa_zink_enabled)
    mesa_stage_dll(mesa_d3d10zink_umd "${MESA_D3D10ZINK_DLL}" "${CMAKE_CURRENT_BINARY_DIR}/mesa-d3d")
    add_dependencies(mesa_gallium mesa_d3d10zink_umd)
endif()
if(_mesa_d3d12_enabled)
    mesa_stage_dll(mesa_d3d10d3d12_umd "${MESA_D3D10D3D12_DLL}" "${CMAKE_CURRENT_BINARY_DIR}/mesa-d3d")
    add_dependencies(mesa_gallium mesa_d3d10d3d12_umd)
endif()
if(_mesa_dozen_enabled)
    mesa_stage_dll(mesa_vulkan_dozen "${MESA_DOZEN_DLL}" "${CMAKE_CURRENT_BINARY_DIR}/mesa-vulkan")
    set(_mesa_dzn_stage "${_mesa_stage}")
    set(_mesa_dzn_manifest "${CMAKE_CURRENT_BINARY_DIR}/mesa-vulkan/dzn_icd.json")
    add_custom_command(
        OUTPUT "${_mesa_dzn_manifest}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/mesa-vulkan"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MESA_DOZEN_MANIFEST}" "${_mesa_dzn_manifest}"
        DEPENDS mesa_gallium_build "${MESA_DOZEN_MANIFEST}"
        VERBATIM)
    add_custom_target(mesa_vulkan_dozen_manifest DEPENDS "${_mesa_dzn_manifest}")
    add_dependencies(mesa_vulkan_dozen mesa_vulkan_dozen_manifest)
    add_dependencies(mesa_gallium mesa_vulkan_dozen)
    add_cd_file(FILE "${_mesa_dzn_manifest}" TARGET mesa_vulkan_dozen_manifest
        DESTINATION reactos/system32 OPTIONAL FOR all)
    add_optional_registry_inf(INF dozen-vulkan.inf REQUIRES "${_mesa_dzn_stage}")
endif()
if(ARCH STREQUAL "riscv64")
    mesa_stage_dll(mesa_vulkan_powervr "${MESA_PVR_DLL}" "${CMAKE_CURRENT_BINARY_DIR}/mesa-vulkan")
    set(_mesa_pvr_stage "${_mesa_stage}")
    set(_mesa_pvr_manifest "${CMAKE_CURRENT_BINARY_DIR}/mesa-vulkan/powervr_mesa_icd.json")
    add_custom_command(
        OUTPUT "${_mesa_pvr_manifest}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MESA_PVR_MANIFEST}" "${_mesa_pvr_manifest}"
        DEPENDS mesa_gallium_build "${MESA_PVR_MANIFEST}"
        VERBATIM)
    add_custom_target(mesa_vulkan_powervr_manifest DEPENDS "${_mesa_pvr_manifest}")
    add_dependencies(mesa_vulkan_powervr mesa_vulkan_powervr_manifest)
    add_cd_file(FILE "${_mesa_pvr_manifest}" TARGET mesa_vulkan_powervr_manifest
        DESTINATION reactos/system32 OPTIONAL FOR all)
    add_optional_registry_inf(INF powervr-vulkan.inf REQUIRES "${_mesa_pvr_stage}")
endif()
message(STATUS "Mesa Gallium (${_mesa_arch}): ReactOS SDK build from ${MESA_SOURCE_DIR}")
