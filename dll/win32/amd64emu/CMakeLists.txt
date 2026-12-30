
if(ARCH STREQUAL "alpha")
    spec2def(amd64emu.dll amd64emu.spec ADD_IMPORTLIB)

    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/amd64emu.exp.o
        COMMAND ${CMAKE_DLLTOOL} -d ${CMAKE_CURRENT_BINARY_DIR}/amd64emu.def -e ${CMAKE_CURRENT_BINARY_DIR}/amd64emu.exp.o -D amd64emu.dll
        DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/amd64emu.def
        COMMENT "Generating Alpha64 amd64emu.exp export object")

    set_source_files_properties(w32ksignature.cpp PROPERTIES COMPILE_OPTIONS "-Wno-missing-declarations;-fpermissive;-Wno-error")
    set_source_files_properties(alpha/cpu_interp.c PROPERTIES COMPILE_OPTIONS "-O3;-mieee")
    set_source_files_properties(alpha/jit_cache.c PROPERTIES COMPILE_OPTIONS "-O3")
    set_source_files_properties(alpha/jit_translate.c PROPERTIES COMPILE_OPTIONS "-O3")

    list(APPEND ALPHA_EMU_SOURCE
        ${LIBERNT_SOURCE_DIR}/dll/ntdll/chpedynfntbl.c
        ${LIBERNT_SOURCE_DIR}/dll/ntdll/chpeunwind.c
        apc.c
        attach.c
        bridge.c
        callback.c
        context.c
        exception.c
        hostcall.c
        image.c
        process.c
        redirect.c
        seh.c
        syscall.c
        thread.c
        usercallback.c
        alpha/cpu_interp.c
        alpha/jit_cache.c
        alpha/jit_translate.c
        signature.cpp
        w32ksignature.cpp
        amd64emu.h)

    add_library(amd64emu MODULE
        ${ALPHA_EMU_SOURCE}
        invoke_alpha.S
        alpha/jit_trampoline.S
        ${CMAKE_CURRENT_BINARY_DIR}/amd64emu_stubs.c
        ${CMAKE_CURRENT_BINARY_DIR}/amd64emu.exp.o)

    set_module_type(amd64emu win32dll ENTRYPOINT 0 IMAGEBASE 0x3d00000000)
    target_include_directories(amd64emu PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${LIBERNT_SOURCE_DIR}/ntos/include
        ${LIBERNT_SOURCE_DIR}/subsystems/win/win32k
        ${LIBERNT_SOURCE_DIR}/subsystems/win/win32k/include)
    target_compile_definitions(amd64emu PRIVATE
        NTDDI_VERSION=${LIBERNT_TARGET_NTDDI}
        _CRT_DECLARE_NONSTDC_NAMES=1
        _CRT_NONSTDC_NO_DEPRECATE)
    target_link_libraries(amd64emu
        ${CMAKE_CURRENT_BINARY_DIR}/amd64emu.exp.o
        crtmath
        libcntpr
        ${PSEH_LIB})
    set_target_properties(amd64emu PROPERTIES CXX_STANDARD 20 CXX_EXTENSIONS ON)
    add_importlibs(amd64emu ntdll)
    add_cd_file(TARGET amd64emu DESTINATION libernt/system32 FOR all)

    add_executable(amd64host host.c)
    set_module_type(amd64host nativecui ENTRYPOINT EmuHostEntry IMAGEBASE 0x3d10000000)
    target_link_options(amd64host PRIVATE -Wl,--stack,0x100000)
    add_importlibs(amd64host amd64emu ntdll)
    add_cd_file(TARGET amd64host DESTINATION libernt/system32 FOR all)
    return()
endif()

include(${LIBERNT_SOURCE_DIR}/submodules/felix86.cmake)
if(NOT FELIX86_AVAILABLE)
    return()
endif()

set(_felix86_adapter ${CMAKE_CURRENT_SOURCE_DIR}/felix86)

add_library(felix86_core OBJECT
    ${FELIX86_CORE_SOURCES}
    ${FELIX86_BISCUIT_SOURCES}
    felix86/core.cpp
    felix86/runtime.cpp)
target_include_directories(felix86_core BEFORE PRIVATE
    ${_felix86_adapter}/override
    ${_felix86_adapter}/compat
    ${FELIX86_INCLUDE_DIRECTORIES}
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${_felix86_adapter})
target_compile_definitions(felix86_core PRIVATE
    SOURCE_PATH_SIZE=${FELIX86_SOURCE_PATH_SIZE}
    FELIX86_NT_VERSION="felix86 ${FELIX86_VERSION}"
    FMT_HEADER_ONLY=1
    FMT_USE_LOCALE=0
    FMT_USE_EXCEPTIONS=0
    _USE_MATH_DEFINES
    _CRT_DECLARE_NONSTDC_NAMES=1
    _CRT_NONSTDC_NO_DEPRECATE
    ${FELIX86_ZYDIS_DEFINITIONS}
    ${FELIX86_SOFTFLOAT_DEFINITIONS})
target_compile_options(felix86_core PRIVATE
    -O2
    "SHELL:-include ${_felix86_adapter}/compat/felix86_nt.h"
    "SHELL:-include ${FELIX86_SOURCE_DIR}/src/felix86/common/assert_override.hpp")
set_property(SOURCE ${FELIX86_CORE_SOURCES} ${FELIX86_BISCUIT_SOURCES} APPEND PROPERTY COMPILE_OPTIONS
    -Wno-format
    -Wno-unused-function
    -Wno-unused-variable
    -Wno-invalid-offsetof
    -Wno-unknown-attributes
    -Wno-c99-designator
    -Wno-pragma-clang-attribute)
set_target_properties(felix86_core PROPERTIES CXX_STANDARD 20 CXX_EXTENSIONS ON)

add_library(felix86_zydis OBJECT ${FELIX86_ZYDIS_SOURCES})
target_include_directories(felix86_zydis PRIVATE ${FELIX86_INCLUDE_DIRECTORIES})
target_compile_definitions(felix86_zydis PRIVATE
    ${FELIX86_ZYDIS_DEFINITIONS}
    NDEBUG=
    ZYDIS_DISABLE_ENCODER
    ZYDIS_DISABLE_AVX512
    ZYDIS_DISABLE_KNC)
target_compile_options(felix86_zydis PRIVATE -O2 -Wno-unused-function -Wno-unused-local-typedef)

add_library(felix86_softfloat OBJECT ${FELIX86_SOFTFLOAT_SOURCES})
target_include_directories(felix86_softfloat PRIVATE ${FELIX86_INCLUDE_DIRECTORIES})
target_compile_definitions(felix86_softfloat PRIVATE ${FELIX86_SOFTFLOAT_DEFINITIONS} INLINE=inline)
target_compile_options(felix86_softfloat PRIVATE
    -O2
    -Wno-unused-function
    -Wno-unused-variable
    -Wno-unused-label
    -Wno-uninitialized-const-pointer
    -Wno-parentheses
    -Wno-implicit-fallthrough)

add_library(felix86_cephes OBJECT ${FELIX86_CEPHES_SOURCES})
target_include_directories(felix86_cephes PRIVATE ${FELIX86_INCLUDE_DIRECTORIES})
target_compile_definitions(felix86_cephes PRIVATE ${FELIX86_SOFTFLOAT_DEFINITIONS})
target_compile_options(felix86_cephes PRIVATE
    -O2
    -fno-builtin
    -Wno-unused-function
    -Wno-unused-variable
    -Wno-parentheses)

spec2def(amd64emu.dll amd64emu.spec ADD_IMPORTLIB)

set_source_files_properties(w32ksignature.cpp PROPERTIES COMPILE_OPTIONS -Wno-missing-declarations)

set(_amd64emu_chpe_sources
    ${LIBERNT_SOURCE_DIR}/dll/ntdll/chpedynfntbl.c
    ${LIBERNT_SOURCE_DIR}/dll/ntdll/chpeunwind.c)
if(RV64X_COMPILER_LAUNCHER AND RV64X_SYSTEM)
    set_source_files_properties(${_amd64emu_chpe_sources} PROPERTIES COMPILE_OPTIONS "-mllvm;-riscv-rv64x")
endif()

list(APPEND SOURCE
    ${_amd64emu_chpe_sources}
    apc.c
    attach.c
    bridge.c
    callback.c
    context.c
    exception.c
    hostcall.c
    image.c
    process.c
    redirect.c
    seh.c
    syscall.c
    thread.c
    usercallback.c
    felix86/codecache.c
    felix86/codewatch.c
    felix86/cpu.c
    felix86/ntsupport.c
    signature.cpp
    w32ksignature.cpp
    amd64emu.h)

add_library(amd64emu MODULE
    ${SOURCE}
    invoke.S
    felix86/support.S
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/expm1.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/log1p.c
    $<TARGET_OBJECTS:felix86_core>
    $<TARGET_OBJECTS:felix86_zydis>
    $<TARGET_OBJECTS:felix86_softfloat>
    $<TARGET_OBJECTS:felix86_cephes>
    ${CMAKE_CURRENT_BINARY_DIR}/amd64emu_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/amd64emu.def)

set_module_type(amd64emu win32dll ENTRYPOINT 0 IMAGEBASE 0x3d00000000)
target_include_directories(amd64emu BEFORE PRIVATE ${_felix86_adapter}/compat)
target_include_directories(amd64emu PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${LIBERNT_SOURCE_DIR}/ntos/include
    ${LIBERNT_SOURCE_DIR}/subsystems/win/win32k
    ${LIBERNT_SOURCE_DIR}/subsystems/win/win32k/include
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math)
target_compile_definitions(amd64emu PRIVATE
    NTDDI_VERSION=${LIBERNT_TARGET_NTDDI}
    _CRT_DECLARE_NONSTDC_NAMES=1
    _CRT_NONSTDC_NO_DEPRECATE)
target_link_libraries(amd64emu
    $<TARGET_FILE:libstdc++>
    $<TARGET_FILE:libsupc++>
    crtmath
    libcntpr
    ${PSEH_LIB})
set_target_properties(amd64emu PROPERTIES CXX_STANDARD 20 CXX_EXTENSIONS ON)
add_importlibs(amd64emu ntdll)
add_cd_file(TARGET amd64emu DESTINATION libernt/system32 FOR all)

add_executable(amd64host host.c)
set_module_type(amd64host nativecui ENTRYPOINT EmuHostEntry IMAGEBASE 0x3d10000000)
target_link_options(amd64host PRIVATE -Wl,--stack,0x100000)
add_importlibs(amd64host amd64emu ntdll)
add_cd_file(TARGET amd64host DESTINATION libernt/system32 FOR all)

set_target_properties(felix86_core felix86_zydis felix86_softfloat felix86_cephes amd64emu amd64host
    PROPERTIES RV64X_EXCLUDE ON)
