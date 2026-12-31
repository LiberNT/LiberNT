# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the probes of the build system tests with the Clang, module, boot loader and layout files of the build
# COPYRIGHT:   Copyright 2026 LiberNT
#
# cmake -S . -B <dir> -G Ninja -DARCH=<arch> -DLIBERNT_SOURCE_DIR=<root> -DLINKER=<ld.lld> -DCMAKE_C_COMPILER=<clang>
#       -DCMAKE_C_COMPILER_TARGET=<triplet>
# modules.txt gets the link order of a kernel module. The probes are built for arm only.

cmake_minimum_required(VERSION 3.19)
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_C_COMPILER_WORKS TRUE)
set(CMAKE_BUILD_TYPE Debug)
project(options C ASM)

set(CMAKE_C_STANDARD_LIBRARIES "")
set(LIBERNT_CLANG_BASE_LINKER_FLAGS "--ld-path=${LINKER} -nostdlib")
set(LIBERNT_BINARY_DIR "${CMAKE_BINARY_DIR}")
set(OPTIMIZE 5)
set(OARCH armv7-a)
set(TUNE generic)
set(_NT_MAJOR 10)
set(_NT_MINOR 0)
set(_LIBERNT_CLANG_BUILD_CONFIG TRUE)
foreach(Tool pefixup armefi bin2c)
    add_executable(native-${Tool} IMPORTED GLOBAL)
    set_property(TARGET native-${Tool} PROPERTY IMPORTED_LOCATION "${CMAKE_COMMAND}")
endforeach()
foreach(Target asm bugcodes psdk xdk)
    add_custom_target(${Target})
endforeach()

if(ARCH STREQUAL "arm")
    # Before clang.cmake, whose compiler runtime this project does not have
    add_library(kbdtest MODULE ../kbdlayout_arm_probe.c ../kbdlayout_arm_probe.def)
    set_target_properties(kbdtest PROPERTIES PREFIX "" SUFFIX ".dll")
    target_compile_options(kbdtest PRIVATE -mthumb -O1)
    target_link_options(kbdtest PRIVATE "$<TARGET_PROPERTY:kbdus,LINK_OPTIONS>")
endif()

include("${LIBERNT_SOURCE_DIR}/sdk/cmake/clang.cmake")
include("${LIBERNT_SOURCE_DIR}/sdk/cmake/CMakeMacros.cmake")
function(add_cd_file)
endfunction()

configure_file(../arm_pool_neon_probe.c "${CMAKE_BINARY_DIR}/pool.c" COPYONLY)
add_library(kernel MODULE "${CMAKE_BINARY_DIR}/pool.c")
set_module_type(kernel kernelmodedriver)
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/modules.txt"
     CONTENT "$<TARGET_GENEX_EVAL:kernel,$<TARGET_PROPERTY:kernel,LINK_LIBRARIES>>")

if(ARCH STREQUAL "arm")
    add_subdirectory("${LIBERNT_SOURCE_DIR}/bootloader" bootloader)
    add_subdirectory("${LIBERNT_SOURCE_DIR}/dll/keyboard" keyboard)
    add_library(plain OBJECT "${CMAKE_BINARY_DIR}/pool.c")
    add_executable(efi "${CMAKE_BINARY_DIR}/pool.c")
    bootloader_efi_application(efi EfiEntry)
    foreach(Target plain kernel efi)
        target_compile_options(${Target} PRIVATE -S -Wno-unused-command-line-argument)
    endforeach()
endif()
