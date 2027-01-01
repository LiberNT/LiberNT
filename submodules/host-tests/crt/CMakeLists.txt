# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     CRT host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

add_executable(crt_fltround t_fltround.c)
target_include_directories(crt_fltround PRIVATE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/crt/math)
target_compile_options(crt_fltround PRIVATE -fno-builtin -Wall -Wextra)
target_link_libraries(crt_fltround PRIVATE m)
add_test(NAME crt.fltround COMMAND crt_fltround)

add_executable(crt_div t_div.c)
target_include_directories(crt_div PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/crt/math)
target_compile_options(crt_div PRIVATE -fno-builtin -Wall -Wextra -Werror)
add_test(NAME crt.div COMMAND crt_div)

# The C runtime has its own C headers, behind the host's Windows ones; its setjmp.h lacks the sigjmp_buf of the host's pseh2.h
set(msvcrt_dir ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/msvcrt)
set_source_files_properties(${msvcrt_dir}/time.c PROPERTIES
    COMPILE_OPTIONS "-Wno-builtin-declaration-mismatch;-I${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine;-I${msvcrt_dir}/include;-I${msvcrt_dir};-I${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/vcruntime/inc"
    COMPILE_DEFINITIONS "__MINGW32__;__stdcall=;__cdecl=;__int64=long long;_WIN32=1;WIN32=1;__time_t_defined;_STRUCT_TIMESPEC;ARRAY_SIZE=_countof;I64_MAX=_I64_MAX;I64_MIN=_I64_MIN;UI64_MAX=_UI64_MAX;_CRTIMP=;_MSVCR_VER=100;sigjmp_buf=jmp_buf;_lrotl=_lrotl;_lrotr=_lrotr;_NO_CRT_STDIO_INLINE")
host_c_test(NAME crt.tzset SOURCE t_tzset.c DEFINES _WIN32_WINNT=0xA00 WINVER=0xA00 SOURCES ${msvcrt_dir}/time.c)

if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64|ARM64)$")
    return()
endif()

enable_language(ASM)
find_package(Threads REQUIRED)

add_executable(crt_chkstk_arm64 t_chkstk.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/crt/except/arm64/chkstk_asm.s)
target_compile_options(crt_chkstk_arm64 PRIVATE $<$<COMPILE_LANGUAGE:C>:-Wall -Wextra>)
target_link_libraries(crt_chkstk_arm64 PRIVATE Threads::Threads)
add_test(NAME crt.chkstk_arm64 COMMAND crt_chkstk_arm64)

add_executable(ke_chkstk_arm64 t_chkstk.c ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm64/chkstk.S)
target_compile_options(ke_chkstk_arm64 PRIVATE $<$<COMPILE_LANGUAGE:C>:-Wall -Wextra>)
target_link_libraries(ke_chkstk_arm64 PRIVATE Threads::Threads)
add_test(NAME ke.chkstk_arm64 COMMAND ke_chkstk_arm64)

find_program(CRT_OBJDUMP NAMES llvm-objdump objdump)
