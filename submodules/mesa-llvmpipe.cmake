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
include("${CMAKE_CURRENT_LIST_DIR}/mesa-cmake.cmake")
find_program(MESA_GLSLANG_VALIDATOR NAMES glslangValidator HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin" REQUIRED)
find_program(MESA_PATCH NAMES patch REQUIRED)
execute_process(COMMAND "${MESA_PYTHON}" -c "import mako, packaging, yaml" RESULT_VARIABLE _mesa_python_status ERROR_VARIABLE _mesa_python_error)
if(NOT _mesa_python_status EQUAL 0)
    message(FATAL_ERROR "Mesa needs Python mako, packaging and PyYAML modules for ${MESA_PYTHON}: ${_mesa_python_error}")
endif()
include("${REACTOS_SOURCE_DIR}/sdk/cmake/nested-build.cmake")

set(MESA_WORK_DIR "${CMAKE_CURRENT_BINARY_DIR}/mesa-llvmpipe")
set(MESA_SDK_LIBDIR "${CMAKE_CURRENT_BINARY_DIR}/softgpu-sdk")
set(MESA_CMAKE_BINARY_DIR "${MESA_WORK_DIR}/softgpu-build")
file(MAKE_DIRECTORY "${MESA_WORK_DIR}")
include(ExternalProject)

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
    ExternalProject_Add_StepDependencies(mesa-llvm configure softgpu_sdk)
    set(_mesa_llvm_dependency mesa-llvm)
endif()

set(MESA_DIRECTX_HEADERS_ROOT "" CACHE PATH "Optional existing DirectX-Headers source tree with its LICENSE")
if(MESA_DIRECTX_HEADERS_ROOT)
    set(_headers "${MESA_DIRECTX_HEADERS_ROOT}")
    if(NOT EXISTS "${_headers}/include/directx/d3d12.h" OR NOT EXISTS "${_headers}/LICENSE")
        message(FATAL_ERROR "MESA_DIRECTX_HEADERS_ROOT must contain DirectX-Headers and its license.")
    endif()
    add_custom_target(directx-headers-build)
else()
    set(_headers "${MESA_WORK_DIR}/directx-headers-source")
    ExternalProject_Add(directx-headers-build
        EXCLUDE_FROM_ALL TRUE
        PREFIX "${MESA_WORK_DIR}/directx-headers-prefix"
        URL https://github.com/microsoft/DirectX-Headers/archive/refs/tags/v1.619.1.tar.gz
        URL_HASH SHA256=6193774904c940eebb9b0c51b816b93dd776cfeb25a951f0f4a58f22387e5008
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_DIR "${_headers}"
        CONFIGURE_COMMAND ""
        BUILD_COMMAND ""
        INSTALL_COMMAND "")
endif()

set(_ec_build)
if(ARCH STREQUAL "arm64" AND ENABLE_FEX_ARM64EC AND NOT ARM64EC_RUNTIME)
    set(_ec_build "${REACTOS_BINARY_DIR}/_fex_arm64ec/submodules/mesa-llvmpipe/softgpu-build")
endif()
set(_package)
if(NOT ARM64EC_RUNTIME)
    set(_archive "${MESA_CMAKE_BINARY_DIR}/libernt-basicrender-source-${ARCH}.zip")
    set(_package
        COMMAND ${REACTOS_NESTED_BUILD} "${MESA_CMAKE_BINARY_DIR}" --target softgpu_prefab
        COMMAND ${CMAKE_COMMAND} "-DARCHIVE=${_archive}" "-DROOT=${_payload_extract}" "-DLICENSES=${_licenses}"
            "-DPYTHON=${MESA_PYTHON}" "-DARCH=${ARCH}" "-DOPTIONS=${_softgpu_options}"
            -P "${CMAKE_CURRENT_LIST_DIR}/mesa-llvmpipe-unpack.cmake"
        BYPRODUCTS "${_archive}" ${_swcore_outputs})
endif()
add_custom_target(mesa-llvmpipe
    COMMAND ${CMAKE_COMMAND} -S "${MESA_SOURCE_DIR}" -B "${MESA_CMAKE_BINARY_DIR}" -G Ninja
        "-DLIBERNT_BUILD_DIR=${REACTOS_BINARY_DIR}" -C "${MESA_SOURCE_DIR}/cmake/softgpu-sdk.cmake"
        ${MESA_CMAKE_ARGS} ${REACTOS_NESTED_COMPILER_LAUNCHER}
        -DMESA_SWCORE:BOOL=ON -DMESA_PREFAB_RELEASE:STRING=source
        "-DMESA_LLVM_ROOT:PATH=${MESA_LLVM_PREFIX}" "-DMESA_LLVM_LICENSE:FILEPATH=${MESA_LLVM_LICENSE_FILE}"
        "-DMESA_DIRECTX_HEADERS_ROOT:PATH=${_headers}" "-DMESA_DIRECTX_LICENSE:FILEPATH=${_headers}/LICENSE"
        "-DMESA_GLSLANG_VALIDATOR:FILEPATH=${MESA_GLSLANG_VALIDATOR}" "-DMESA_ARM64EC_BUILD_DIR:PATH=${_ec_build}"
    ${_package}
    USES_TERMINAL VERBATIM)
add_dependencies(mesa-llvmpipe softgpu_sdk directx-headers-build ${_mesa_llvm_dependency})
if(_ec_build)
    add_dependencies(mesa-llvmpipe fex_arm64ec_runtime)
endif()
if(NOT ARM64EC_RUNTIME)
    add_dependencies(mesa-llvmpipe vulkan-1)
    add_dependencies(submodules mesa-llvmpipe)
endif()
message(STATUS "BasicRender: shared software stack from ${MESA_SOURCE_DIR}, Windows LLVM ${MESA_LLVM_PREFIX}")
