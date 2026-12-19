# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Ahmed ARIF
# Optional modern Mesa build. Upstream sources retain their original licenses.

if(NOT ENABLE_MESA_LLVMPIPE AND NOT MESA_SOFTGPU_D3D)
    return()
endif()
if(CMAKE_VERSION VERSION_LESS 3.24)
    message(FATAL_ERROR "The optional Mesa LLVMpipe build requires CMake 3.24 or newer.")
endif()
if(NOT ARCH MATCHES "^(amd64|arm64|i386|riscv64)$")
    message(FATAL_ERROR "Mesa LLVMpipe requires an amd64, arm64, i386 or riscv64 ReactOS target.")
endif()
if(NOT CMAKE_C_COMPILER_ID STREQUAL "Clang" OR MSVC)
    message(FATAL_ERROR "Mesa LLVMpipe requires the RosBE Clang toolchain.")
endif()
if(NOT TARGET mesa_gallium_build)
    message(FATAL_ERROR "Mesa LLVMpipe requires MESA_GALLIUM_FROM_SOURCE or MESA_SOFTGPU_D3D, which build Mesa.")
endif()

set(MESA_SOURCE_DIR "${REACTOS_SOURCE_DIR}/submodules/mesa")
if(NOT EXISTS "${MESA_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "The vendored Mesa source is missing at ${MESA_SOURCE_DIR}")
endif()

# Parallelism is inherited at build time; discard the old fixed job limit.
unset(MESA_BUILD_JOBS CACHE)
set(MESA_LLVM_ROOT "" CACHE PATH "Optional prebuilt Windows static LLVM installation for the selected architecture")

set(MESA_ARCH_FLAGS)
if(ARCH STREQUAL "amd64")
    set(MESA_CPU x86_64)
    set(MESA_LLVM_TARGET X86)
    set(MESA_ARCH_FLAGS -mlong-double-64)
elseif(ARCH STREQUAL "i386")
    set(MESA_CPU i686)
    set(MESA_LLVM_TARGET X86)
    set(MESA_ARCH_FLAGS -mlong-double-64)
elseif(ARCH STREQUAL "riscv64")
    set(MESA_CPU riscv64)
    set(MESA_LLVM_TARGET RISCV)
    set(MESA_ARCH_FLAGS -march=${OARCH} -mabi=lp64 -mcmodel=medany -mno-relax)
else()
    set(MESA_CPU aarch64)
    set(MESA_LLVM_TARGET AArch64)
endif()
if(ARM64EC_RUNTIME)
    set(MESA_SDK_ARCH arm64ec)
    set(MESA_TRIPLE arm64ec-w64-mingw32)
elseif(ARCH STREQUAL "i386")
    set(MESA_SDK_ARCH i386)
    set(MESA_TRIPLE i686-w64-mingw32)
else()
    set(MESA_SDK_ARCH ${MESA_CPU})
    set(MESA_TRIPLE "${MESA_CPU}-w64-mingw32")
endif()
find_program(MESA_STRIP NAMES llvm-strip HINTS "${REACTOS_CLANG_LLVM_MINGW_ROOT}/bin" NO_CACHE REQUIRED)
find_program(MESA_NINJA NAMES ninja REQUIRED)
find_program(MESA_PYTHON NAMES python3 python REQUIRED)
find_program(MESA_PATCH NAMES patch REQUIRED)
execute_process(COMMAND "${MESA_PYTHON}" -c "import mako, packaging, yaml" RESULT_VARIABLE _mesa_python_status ERROR_VARIABLE _mesa_python_error)
if(NOT _mesa_python_status EQUAL 0)
    message(FATAL_ERROR "Mesa needs Python mako, packaging and PyYAML modules for ${MESA_PYTHON}: ${_mesa_python_error}")
endif()
include("${REACTOS_SOURCE_DIR}/sdk/cmake/nested-build.cmake")

set(MESA_WORK_DIR "${CMAKE_CURRENT_BINARY_DIR}/mesa-llvmpipe")
set(MESA_SDK_LIBDIR "${MESA_WORK_DIR}/reactos-sdk-lib")
set(MESA_CMAKE_BINARY_DIR "${REACTOS_BINARY_DIR}/dll/opengl/mesa_gallium/mesa-source/cmake-build")
set(MESA_LAVAPIPE_BUILD_DLL "${MESA_CMAKE_BINARY_DIR}/src/gallium/targets/lavapipe/vulkan_lvp.dll")
set(MESA_LAVAPIPE_BUILD_MANIFEST "${MESA_CMAKE_BINARY_DIR}/src/gallium/targets/lavapipe/lvp_icd.json")
set(MESA_LAVAPIPE_DLL "${MESA_WORK_DIR}/vulkan_lvp.dll")
set(MESA_LAVAPIPE_MANIFEST "${MESA_WORK_DIR}/lvp_icd.json")
set(VULKAN_HEADERS_SOURCE_DIR "${MESA_WORK_DIR}/vulkan-headers-source")
set(VULKAN_HEADERS_BINARY_DIR "${MESA_WORK_DIR}/vulkan-headers-build")
set(VULKAN_HEADERS_PREFIX "${MESA_WORK_DIR}/vulkan-headers-install")
set(DIRECTX_HEADERS_SOURCE_DIR "${MESA_WORK_DIR}/directx-headers-source")
set(DIRECTX_HEADERS_BINARY_DIR "${MESA_WORK_DIR}/directx-headers-build")
set(DIRECTX_HEADERS_PREFIX "${MESA_WORK_DIR}/directx-headers-install")
set(VULKAN_LOADER_SOURCE_DIR "${MESA_WORK_DIR}/vulkan-loader-source")
set(VULKAN_LOADER_BINARY_DIR "${MESA_WORK_DIR}/vulkan-loader-build")
set(VULKAN_LOADER_DLL "${MESA_WORK_DIR}/vulkan-1.dll")
set(MESA_LICENSES "${MESA_WORK_DIR}/mesa-licenses.zip")
file(MAKE_DIRECTORY "${MESA_WORK_DIR}")
include(ExternalProject)

set(_mesa_sdk_targets
    msvcrtex libucrtbase libmsvcrt libkernel32 libntdll ucrtoldnames libuser32 libgdi32 libwinspool
    libshell32 libole32 liboleaut32 uuid libcomdlg32 libadvapi32 libcfgmgr32 libpsapi libws2_32)
if(ARM64EC_RUNTIME)
    list(APPEND _mesa_sdk_targets chpe)
elseif(ARCH STREQUAL "arm64")
    list(APPEND _mesa_sdk_targets setjmp loadconfig)
endif()
export_sdk_libraries(mesa_llvmpipe_sdk_libs "${MESA_SDK_LIBDIR}"
    LIBRARIES ${_mesa_sdk_targets}
    DEPENDS ${_mesa_sdk_targets} ucrtoldnames_target)
string(JOIN " " _mesa_sdk_arch_flags ${MESA_ARCH_FLAGS})
set(MESA_SDK_CMAKE_ARGS
    -DCMAKE_TOOLCHAIN_FILE:FILEPATH=${REACTOS_SOURCE_DIR}/submodules/reactos-sdk.cmake
    -DCMAKE_CXX_SCAN_FOR_MODULES:BOOL=OFF
    -DCMAKE_MAKE_PROGRAM:FILEPATH=${MESA_NINJA}
    -DREACTOS_CLANG_LLVM_MINGW_ROOT:PATH=${REACTOS_CLANG_LLVM_MINGW_ROOT}
    -DREACTOS_SDK_ARCH:STRING=${MESA_SDK_ARCH}
    -DREACTOS_SDK_TRIPLE:STRING=${MESA_TRIPLE}
    "-DREACTOS_SDK_ARCH_FLAGS:STRING=${_mesa_sdk_arch_flags}"
    -DREACTOS_SDK_SOURCE_DIR:PATH=${REACTOS_SOURCE_DIR}
    -DREACTOS_SDK_BUILD_DIR:PATH=${REACTOS_BINARY_DIR}
    -DREACTOS_SDK_LIBDIR:PATH=${MESA_SDK_LIBDIR}
    -DREACTOS_SDK_CXX_RUNTIME:PATH=${REACTOS_LIBCXX_ROOT})

set(_mesa_llvm_dependency)
if(MESA_LLVM_ROOT)
    get_filename_component(MESA_LLVM_PREFIX "${MESA_LLVM_ROOT}" ABSOLUTE)
    if(NOT EXISTS "${MESA_LLVM_PREFIX}/lib/cmake/llvm/LLVMConfig.cmake")
        message(FATAL_ERROR "MESA_LLVM_ROOT must contain lib/cmake/llvm/LLVMConfig.cmake and Windows static LLVM libraries.")
    endif()
    set(MESA_LLVM_LICENSE_FILE "" CACHE FILEPATH "LLVM license file accompanying a prebuilt MESA_LLVM_ROOT")
    if(NOT EXISTS "${MESA_LLVM_LICENSE_FILE}")
        message(FATAL_ERROR "Set MESA_LLVM_LICENSE_FILE to the license shipped with the prebuilt LLVM libraries.")
    endif()
else()
    set(MESA_LLVM_PREFIX "${MESA_WORK_DIR}/llvm-install")
    set(_mesa_llvm_patch_args PATCH_COMMAND ${MESA_PATCH} -p1 -i "${REACTOS_SOURCE_DIR}/submodules/llvm-reactos-sdk.patch")
    set(_mesa_llvm_abi_args)
    if(ARM64EC_RUNTIME)
        list(APPEND _mesa_llvm_patch_args COMMAND ${MESA_PATCH} -p1 -i "${REACTOS_SOURCE_DIR}/submodules/llvm-arm64ec.patch")
        set(_mesa_llvm_abi_args -DLLVM_DISABLE_ASSEMBLY_FILES=ON)
    endif()
    set(MESA_LLVM_SOURCE_ROOT "" CACHE PATH "Optional existing LLVM 22.1.8 source tree to reuse across architectures")
    if(MESA_LLVM_SOURCE_ROOT)
        get_filename_component(_mesa_llvm_source "${MESA_LLVM_SOURCE_ROOT}" ABSOLUTE)
        if(NOT EXISTS "${_mesa_llvm_source}/llvm/CMakeLists.txt" OR NOT EXISTS "${_mesa_llvm_source}/cmake/Modules/LLVMVersion.cmake")
            message(FATAL_ERROR "MESA_LLVM_SOURCE_ROOT must point to an extracted LLVM 22.1.8 source tree.")
        endif()
        file(READ "${_mesa_llvm_source}/cmake/Modules/LLVMVersion.cmake" _mesa_llvm_version)
        if(NOT _mesa_llvm_version MATCHES "set\\(LLVM_VERSION_MAJOR 22\\)" OR NOT _mesa_llvm_version MATCHES "set\\(LLVM_VERSION_MINOR 1\\)" OR NOT _mesa_llvm_version MATCHES "set\\(LLVM_VERSION_PATCH 8\\)")
            message(FATAL_ERROR "MESA_LLVM_SOURCE_ROOT must contain LLVM 22.1.8, matching the pinned dependency.")
        endif()
        set(_mesa_llvm_download DOWNLOAD_COMMAND "")
    else()
        set(_mesa_llvm_source "${MESA_WORK_DIR}/llvm-source")
        set(_mesa_llvm_download
            URL https://github.com/llvm/llvm-project/releases/download/llvmorg-22.1.8/llvm-project-22.1.8.src.tar.xz
            URL_HASH SHA256=922f1817a0df7b1489272d18134ee0087a8b068828f87ac63b9861b1a9965888
            TIMEOUT 900
            INACTIVITY_TIMEOUT 120
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    endif()
    set(MESA_LLVM_LICENSE_FILE "${_mesa_llvm_source}/llvm/LICENSE.TXT")
    # LLVM bootstraps its host TableGen executables when cross-compiling; do
    # not run target Windows llvm-config/TableGen on the build host.
    ExternalProject_Add(mesa-llvm
        EXCLUDE_FROM_ALL TRUE
        PREFIX "${MESA_WORK_DIR}/llvm-prefix"
        ${_mesa_llvm_download}
        SOURCE_DIR "${_mesa_llvm_source}"
        SOURCE_SUBDIR llvm
        BINARY_DIR "${MESA_WORK_DIR}/llvm-build"
        ${_mesa_llvm_patch_args}
        CMAKE_GENERATOR Ninja
        CMAKE_ARGS
            ${MESA_SDK_CMAKE_ARGS}
            -DCMAKE_TRY_COMPILE_TARGET_TYPE:STRING=EXECUTABLE
            ${REACTOS_NESTED_COMPILER_LAUNCHER}
            -DCMAKE_BUILD_TYPE=Release
            -DCMAKE_INSTALL_PREFIX=${MESA_LLVM_PREFIX}
            -DLLVM_HOST_TRIPLE=${MESA_TRIPLE}
            -DLLVM_DEFAULT_TARGET_TRIPLE=${MESA_TRIPLE}
            -DLLVM_TARGETS_TO_BUILD=${MESA_LLVM_TARGET}
            -DLLVM_TARGET_ARCH=${MESA_CPU}
            ${_mesa_llvm_abi_args}
            -DLLVM_ENABLE_PROJECTS=
            -DLLVM_ENABLE_RUNTIMES=
            -DLLVM_ENABLE_RTTI=ON
            -DLLVM_ENABLE_EH=OFF
            -DLLVM_ENABLE_ASSERTIONS=OFF
            -DLLVM_ENABLE_ZLIB=OFF
            -DLLVM_ENABLE_ZSTD=OFF
            -DLLVM_ENABLE_LIBXML2=OFF
            -DLLVM_ENABLE_LIBEDIT=OFF
            -DLLVM_ENABLE_TERMINFO=OFF
            -DLLVM_ENABLE_FFI=OFF
            -DLLVM_INCLUDE_TESTS=OFF
            -DLLVM_INCLUDE_EXAMPLES=OFF
            -DLLVM_INCLUDE_BENCHMARKS=OFF
            -DLLVM_INCLUDE_DOCS=OFF
            -DLLVM_BUILD_TOOLS=OFF
            -DLLVM_INCLUDE_TOOLS=OFF
            -DLLVM_BUILD_LLVM_DYLIB=OFF
            -DLLVM_LINK_LLVM_DYLIB=OFF
            -DBUILD_SHARED_LIBS=OFF
        BUILD_COMMAND ${REACTOS_NESTED_BUILD} <BINARY_DIR>
        INSTALL_COMMAND ${CMAKE_COMMAND} --install <BINARY_DIR>
        USES_TERMINAL_CONFIGURE TRUE
        USES_TERMINAL_BUILD TRUE)
    ExternalProject_Add_StepDependencies(mesa-llvm configure mesa_llvmpipe_sdk_libs)
    set(_mesa_llvm_dependency mesa-llvm)
endif()

if(NOT (ENABLE_MESA_LLVMPIPE AND MESA_LLVMPIPE_FROM_SOURCE AND TARGET mesa_gallium))
    # Only the Basic Render Direct3D drivers: they carry Mesa and LLVM, so their licenses ship with them
    set(MESA_SOFTGPU_LICENSES "${MESA_WORK_DIR}/mesa-softgpu-licenses.zip")
    add_custom_command(
        OUTPUT "${MESA_SOFTGPU_LICENSES}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${MESA_WORK_DIR}/softgpu-license-bundle"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MESA_SOURCE_DIR}/docs/license.rst" "${MESA_WORK_DIR}/softgpu-license-bundle/Mesa-LICENSE.rst"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${MESA_SOURCE_DIR}/licenses" "${MESA_WORK_DIR}/softgpu-license-bundle/mesa"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MESA_LLVM_LICENSE_FILE}" "${MESA_WORK_DIR}/softgpu-license-bundle/LLVM-LICENSE.TXT"
        COMMAND ${CMAKE_COMMAND} -E chdir "${MESA_WORK_DIR}/softgpu-license-bundle" ${CMAKE_COMMAND} -E tar cf "${MESA_SOFTGPU_LICENSES}" --format=zip Mesa-LICENSE.rst mesa LLVM-LICENSE.TXT
        DEPENDS mesa_gallium_build ${_mesa_llvm_dependency}
        VERBATIM)
    add_custom_target(mesa-softgpu-licenses DEPENDS "${MESA_SOFTGPU_LICENSES}")
    add_cd_file(FILE "${MESA_SOFTGPU_LICENSES}" TARGET mesa-softgpu-licenses DESTINATION reactos/3rdParty FOR all)
    add_dependencies(submodules mesa-softgpu-licenses)
    message(STATUS "Modern Mesa: Basic Render Direct3D drivers on LLVMpipe ${MESA_CPU}, Windows LLVM ${MESA_LLVM_PREFIX}")
    return()
endif()
if(NOT (ARCH MATCHES "^(amd64|arm64|i386|riscv64)$" AND NOT ARM64EC_RUNTIME))
    message(STATUS "Modern Mesa: LLVMpipe ${MESA_CPU}, source ${MESA_SOURCE_DIR}, Windows LLVM ${MESA_LLVM_PREFIX}")
    return()
endif()

# Keep the loader and headers on the same release as Mesa's Vulkan API files.
ExternalProject_Add(vulkan-headers-build
    EXCLUDE_FROM_ALL TRUE
    PREFIX "${MESA_WORK_DIR}/vulkan-headers-prefix"
    URL https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/v1.4.354.tar.gz
    URL_HASH SHA256=4ca3606e57728febf8aef097c9d7ba6c52385955bb4a6dc06fcf9fc3d76541de
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_DIR "${VULKAN_HEADERS_SOURCE_DIR}"
    BINARY_DIR "${VULKAN_HEADERS_BINARY_DIR}"
    CMAKE_GENERATOR Ninja
    CMAKE_ARGS
        -DCMAKE_MAKE_PROGRAM=${MESA_NINJA}
        -DCMAKE_BUILD_TYPE=Release
        -DCMAKE_INSTALL_PREFIX=${VULKAN_HEADERS_PREFIX}
        -DVULKAN_HEADERS_ENABLE_TESTS=OFF
    BUILD_COMMAND ""
    INSTALL_COMMAND ${CMAKE_COMMAND} --install <BINARY_DIR>
    BUILD_BYPRODUCTS "${VULKAN_HEADERS_PREFIX}/include/vulkan/vulkan.h"
    USES_TERMINAL_CONFIGURE TRUE)

ExternalProject_Add(directx-headers-build
    EXCLUDE_FROM_ALL TRUE
    PREFIX "${MESA_WORK_DIR}/directx-headers-prefix"
    URL https://github.com/microsoft/DirectX-Headers/archive/refs/tags/v1.619.1.tar.gz
    URL_HASH SHA256=6193774904c940eebb9b0c51b816b93dd776cfeb25a951f0f4a58f22387e5008
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_DIR "${DIRECTX_HEADERS_SOURCE_DIR}"
    BINARY_DIR "${DIRECTX_HEADERS_BINARY_DIR}"
    CMAKE_GENERATOR Ninja
    CMAKE_ARGS
        ${MESA_SDK_CMAKE_ARGS}
        ${REACTOS_NESTED_COMPILER_LAUNCHER}
        -DCMAKE_BUILD_TYPE=Release
        -DCMAKE_INSTALL_PREFIX=${DIRECTX_HEADERS_PREFIX}
        -DBUILD_TESTING=OFF
        -DDXHEADERS_BUILD_TEST=OFF
        -DDXHEADERS_BUILD_GOOGLE_TEST=OFF
        -DDXHEADERS_INSTALL=ON
    INSTALL_COMMAND ${CMAKE_COMMAND} --install <BINARY_DIR>
    BUILD_BYPRODUCTS
        "${DIRECTX_HEADERS_PREFIX}/include/directx/d3d12.h"
        "${DIRECTX_HEADERS_PREFIX}/include/dxguids/dxguids.h"
    USES_TERMINAL_CONFIGURE TRUE
    USES_TERMINAL_BUILD TRUE)
ExternalProject_Add_StepDependencies(directx-headers-build configure mesa_llvmpipe_sdk_libs)

ExternalProject_Add(vulkan-loader-build
    EXCLUDE_FROM_ALL TRUE
    DEPENDS vulkan-headers-build
    PREFIX "${MESA_WORK_DIR}/vulkan-loader-prefix"
    URL https://github.com/KhronosGroup/Vulkan-Loader/archive/refs/tags/v1.4.354.tar.gz
    URL_HASH SHA256=4ecec678f4f356ccab8074d3dda89cd898fc40c6dd98f2e027cc8192fefc9b46
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_DIR "${VULKAN_LOADER_SOURCE_DIR}"
    BINARY_DIR "${VULKAN_LOADER_BINARY_DIR}"
    PATCH_COMMAND ${CMAKE_COMMAND}
        -DPATCH_EXECUTABLE=${MESA_PATCH}
        -DSOURCE_DIR=<SOURCE_DIR>
        -DPATCH_FILE=${CMAKE_CURRENT_LIST_DIR}/vulkan-loader-reactos.patch
        -P ${CMAKE_CURRENT_LIST_DIR}/vulkan-loader-apply-patch.cmake
    CMAKE_GENERATOR Ninja
    CMAKE_ARGS
        ${MESA_SDK_CMAKE_ARGS}
        ${REACTOS_NESTED_COMPILER_LAUNCHER}
        -DCMAKE_BUILD_TYPE=Release
        -DCMAKE_PREFIX_PATH=${VULKAN_HEADERS_PREFIX}
        -DUSE_GAS=ON
        -DBUILD_TESTS=OFF
        -DBUILD_WERROR=OFF
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --target vulkan
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS "${VULKAN_LOADER_BINARY_DIR}/loader/vulkan-1.dll"
    USES_TERMINAL_CONFIGURE TRUE
    USES_TERMINAL_BUILD TRUE)
ExternalProject_Add_StepDependencies(vulkan-loader-build configure mesa_llvmpipe_sdk_libs)

# Declare the packaged files at the step that actually creates them. This
# also regenerates any file if it was removed after a successful build.
add_custom_command(
    OUTPUT "${MESA_LAVAPIPE_DLL}" "${MESA_LAVAPIPE_MANIFEST}" "${VULKAN_LOADER_DLL}" "${MESA_LICENSES}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MESA_LAVAPIPE_BUILD_DLL}" "${MESA_LAVAPIPE_DLL}"
    COMMAND ${MESA_STRIP} --strip-debug "${MESA_LAVAPIPE_DLL}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MESA_LAVAPIPE_BUILD_MANIFEST}" "${MESA_LAVAPIPE_MANIFEST}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${VULKAN_LOADER_BINARY_DIR}/loader/vulkan-1.dll" "${VULKAN_LOADER_DLL}"
    COMMAND ${MESA_STRIP} --strip-debug "${VULKAN_LOADER_DLL}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${MESA_WORK_DIR}/license-bundle"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MESA_SOURCE_DIR}/docs/license.rst" "${MESA_WORK_DIR}/license-bundle/Mesa-LICENSE.rst"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${MESA_SOURCE_DIR}/licenses" "${MESA_WORK_DIR}/license-bundle/mesa"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MESA_LLVM_LICENSE_FILE}" "${MESA_WORK_DIR}/license-bundle/LLVM-LICENSE.TXT"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${VULKAN_HEADERS_SOURCE_DIR}/LICENSE.md" "${MESA_WORK_DIR}/license-bundle/Vulkan-Headers-LICENSE.md"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${VULKAN_HEADERS_SOURCE_DIR}/LICENSES" "${MESA_WORK_DIR}/license-bundle/vulkan-headers"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${VULKAN_LOADER_SOURCE_DIR}/LICENSE.txt" "${MESA_WORK_DIR}/license-bundle/Vulkan-Loader-LICENSE.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${VULKAN_LOADER_SOURCE_DIR}/LICENSES" "${MESA_WORK_DIR}/license-bundle/vulkan-loader"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${DIRECTX_HEADERS_SOURCE_DIR}/LICENSE" "${MESA_WORK_DIR}/license-bundle/DirectX-Headers-LICENSE.txt"
    COMMAND ${CMAKE_COMMAND} -E chdir "${MESA_WORK_DIR}/license-bundle" ${CMAKE_COMMAND} -E tar cf "${MESA_LICENSES}" --format=zip Mesa-LICENSE.rst mesa LLVM-LICENSE.TXT Vulkan-Headers-LICENSE.md vulkan-headers Vulkan-Loader-LICENSE.txt vulkan-loader DirectX-Headers-LICENSE.txt
    DEPENDS mesa_gallium_build vulkan-loader-build
        "${MESA_LAVAPIPE_BUILD_DLL}"
        "${MESA_LAVAPIPE_BUILD_MANIFEST}"
        "${VULKAN_LOADER_BINARY_DIR}/loader/vulkan-1.dll"
    VERBATIM)

add_custom_target(mesa-llvmpipe DEPENDS "${MESA_LAVAPIPE_DLL}" "${MESA_LAVAPIPE_MANIFEST}" "${VULKAN_LOADER_DLL}" "${MESA_LICENSES}")
add_dependencies(mesa-llvmpipe mesa_gallium)
add_cd_file(FILE "${MESA_LAVAPIPE_DLL}" TARGET mesa-llvmpipe DESTINATION reactos/system32 FOR all)
add_cd_file(FILE "${MESA_LAVAPIPE_MANIFEST}" TARGET mesa-llvmpipe DESTINATION reactos/system32 FOR all)
add_cd_file(FILE "${VULKAN_LOADER_DLL}" TARGET mesa-llvmpipe DESTINATION reactos/system32 FOR all)
add_cd_file(FILE "${MESA_LICENSES}" TARGET mesa-llvmpipe DESTINATION reactos/3rdParty FOR all)
add_registry_inf(mesa-llvmpipe.inf)
add_dependencies(submodules mesa-llvmpipe)
if(ARCH STREQUAL "arm64")
    set(_mesa_wgl_profile "VC4/V3D/LLVMpipe WGL")
else()
    set(_mesa_wgl_profile "LLVMpipe WGL")
endif()
message(STATUS "Modern Mesa: ${_mesa_wgl_profile} and Lavapipe Vulkan ${MESA_CPU}, source ${MESA_SOURCE_DIR}, Windows LLVM ${MESA_LLVM_PREFIX}")
