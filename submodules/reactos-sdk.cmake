# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Ahmed ARIF <arif.ing@outlook.com>
#
# Toolchain for the nested third-party builds (Mesa, FEX) against the ReactOS
# SDK headers, the ReactOS CRT and import libraries, and the tree's matching
# libc++ runtime.

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR "${LIBERNT_SDK_ARCH}")
if(NOT DEFINED CMAKE_TRY_COMPILE_TARGET_TYPE)
    set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
endif()
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES
    LIBERNT_SDK_ARCH LIBERNT_SDK_TRIPLE LIBERNT_SDK_ARCH_FLAGS LIBERNT_SDK_SOURCE_DIR
    LIBERNT_SDK_BUILD_DIR LIBERNT_SDK_LIBDIR LIBERNT_SDK_CXX_RUNTIME LIBERNT_SDK_CRT
    LIBERNT_CLANG_LLVM_MINGW_ROOT CMAKE_C_COMPILER_LAUNCHER CMAKE_CXX_COMPILER_LAUNCHER)
if(NOT DEFINED LIBERNT_SDK_CRT)
    set(LIBERNT_SDK_CRT full)
endif()

set(CMAKE_C_COMPILER "${LIBERNT_CLANG_LLVM_MINGW_ROOT}/bin/clang")
set(CMAKE_CXX_COMPILER "${LIBERNT_CLANG_LLVM_MINGW_ROOT}/bin/clang++")
set(CMAKE_ASM_COMPILER "${CMAKE_C_COMPILER}")
set(CMAKE_C_COMPILER_TARGET "${LIBERNT_SDK_TRIPLE}")
set(CMAKE_CXX_COMPILER_TARGET "${LIBERNT_SDK_TRIPLE}")
set(CMAKE_ASM_COMPILER_TARGET "${LIBERNT_SDK_TRIPLE}")
# The toolchain ships no clang-scan-deps, and no nested build uses C++ modules.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_AR "${LIBERNT_CLANG_LLVM_MINGW_ROOT}/bin/llvm-ar")
set(CMAKE_RANLIB "${LIBERNT_CLANG_LLVM_MINGW_ROOT}/bin/llvm-ranlib")
set(CMAKE_LINKER "${LIBERNT_CLANG_LLVM_MINGW_ROOT}/bin/ld.lld")
set(CMAKE_RC_COMPILER "${LIBERNT_CLANG_LLVM_MINGW_ROOT}/bin/llvm-windres")
set(CMAKE_DLLTOOL "${LIBERNT_CLANG_LLVM_MINGW_ROOT}/bin/llvm-dlltool")
set(CMAKE_NM "${LIBERNT_CLANG_LLVM_MINGW_ROOT}/bin/llvm-nm")
set(CMAKE_OBJCOPY "${LIBERNT_CLANG_LLVM_MINGW_ROOT}/bin/llvm-objcopy")
set(CMAKE_STRIP "${LIBERNT_CLANG_LLVM_MINGW_ROOT}/bin/llvm-strip")

include("${CMAKE_CURRENT_LIST_DIR}/reactos-sdk-flags.cmake")
reactos_sdk_flags(_reactos_sdk
    COMPILER "${CMAKE_C_COMPILER}"
    ARCH "${LIBERNT_SDK_ARCH}"
    ARCH_FLAGS "${LIBERNT_SDK_ARCH_FLAGS}"
    SOURCE_DIR "${LIBERNT_SDK_SOURCE_DIR}"
    BUILD_DIR "${LIBERNT_SDK_BUILD_DIR}"
    LIBDIR "${LIBERNT_SDK_LIBDIR}"
    CXX_RUNTIME "${LIBERNT_SDK_CXX_RUNTIME}"
    CRT "${LIBERNT_SDK_CRT}")

set(CMAKE_C_FLAGS "${_reactos_sdk_C_FLAGS}" CACHE STRING "C flags" FORCE)
set(CMAKE_CXX_FLAGS "${_reactos_sdk_CXX_FLAGS}" CACHE STRING "C++ flags" FORCE)
set(CMAKE_ASM_FLAGS "${_reactos_sdk_ASM_FLAGS}" CACHE STRING "ASM flags" FORCE)
set(CMAKE_RC_FLAGS "--target=${LIBERNT_SDK_TRIPLE} ${_reactos_sdk_RC_FLAGS}" CACHE STRING "RC flags" FORCE)
set(_reactos_sdk_windows_libraries)
if(LIBERNT_SDK_CRT STREQUAL "full")
    set(_reactos_sdk_windows_libraries "-lkernel32 -luser32 -lgdi32 -lwinspool -lshell32 -lole32 -loleaut32 -luuid -lcomdlg32 -ladvapi32 ")
endif()
set(CMAKE_C_STANDARD_LIBRARIES "${_reactos_sdk_windows_libraries}${_reactos_sdk_C_LIBRARIES}" CACHE STRING "Standard C libraries" FORCE)
set(CMAKE_CXX_STANDARD_LIBRARIES "${_reactos_sdk_windows_libraries}${_reactos_sdk_CXX_LIBRARIES}" CACHE STRING "Standard C++ libraries" FORCE)

set(_reactos_sdk_link "${_reactos_sdk_LINK_FLAGS}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${_reactos_sdk_link} -Wl,-entry,DllMainCRTStartup")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${_reactos_sdk_link} -Wl,-entry,DllMainCRTStartup")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${_reactos_sdk_link} -Wl,-entry,mainCRTStartup")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
