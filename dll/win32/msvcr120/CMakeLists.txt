set(MSVCRT_DIR ${REACTOS_SOURCE_DIR}/dll/win32/msvcrt)

remove_definitions(-D_CRT_NON_CONFORMING_SWPRINTFS)

if(MSVC AND LTCG)
    add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/GL->)
endif()

get_property(INCLUDE_DIRS DIRECTORY . PROPERTY INCLUDE_DIRECTORIES)
list(REMOVE_ITEM INCLUDE_DIRS "${REACTOS_SOURCE_DIR}/sdk/include/crt")
set_property(DIRECTORY . PROPERTY INCLUDE_DIRECTORIES ${INCLUDE_DIRS})
include_directories(${MSVCRT_DIR}/include ${MSVCRT_DIR})
include_directories(BEFORE ${REACTOS_SOURCE_DIR}/sdk/include/wine)

add_definitions(
    -D_CRTIMP=
    -D_MSVCR_VER=120
    -DARRAY_SIZE=_countof
    -DI64_MIN=_I64_MIN
    -DI64_MAX=_I64_MAX
    -DUI64_MAX=_UI64_MAX
    -Dx87_asin=asin
    -Dmath_error=_invoke_matherr
    -Dasm_sqrt=sqrt
    -Dasm_sqrtf=sqrtf
)

spec2def(msvcr120.dll msvcr120.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    ${MSVCRT_DIR}/concurrency.c
    ${MSVCRT_DIR}/console.c
    ${MSVCRT_DIR}/cpp.c
    ${MSVCRT_DIR}/ctype.c
    ${MSVCRT_DIR}/data.c
    ${MSVCRT_DIR}/dir.c
    ${MSVCRT_DIR}/environ.c
    ${MSVCRT_DIR}/errno.c
    ${MSVCRT_DIR}/except.c
    ${MSVCRT_DIR}/exception_ptr.c
    ${MSVCRT_DIR}/exit.c
    ${MSVCRT_DIR}/file.c
    ${MSVCRT_DIR}/heap.c
    ${MSVCRT_DIR}/locale.c
    ${MSVCRT_DIR}/lock.c
    ${MSVCRT_DIR}/main.c
    ${MSVCRT_DIR}/math.c
    ${MSVCRT_DIR}/mbcs.c
    ${MSVCRT_DIR}/misc.c
    ${MSVCRT_DIR}/process.c
    ${MSVCRT_DIR}/scanf.c
    ${MSVCRT_DIR}/sincos.c
    ${MSVCRT_DIR}/string.c
    ${MSVCRT_DIR}/thread.c
    ${MSVCRT_DIR}/time.c
    ${MSVCRT_DIR}/undname.c
    ${MSVCRT_DIR}/wcs.c
    ${MSVCRT_DIR}/reactos/system.cpp)

if(ARCH STREQUAL "i386")
    add_definitions(
        -D__ASM_USE_THISCALL_WRAPPER
        -DRtlUnwind=__wine_RtlUnwind)
    list(APPEND SOURCE ${MSVCRT_DIR}/except_i386.c)
    list(APPEND ASM_SOURCE
        ${MSVCRT_DIR}/i386/__wine_RtlUnwind.s
        ${MSVCRT_DIR}/i386/inout.s)
elseif(ARCH STREQUAL "amd64")
    list(APPEND SOURCE ${MSVCRT_DIR}/except_x86_64.c)
elseif(ARCH STREQUAL "arm")
    list(APPEND SOURCE ${MSVCRT_DIR}/except_arm.c)
elseif(ARM64EC_RUNTIME)
    list(APPEND SOURCE ${MSVCRT_DIR}/except_arm64ec.c)
elseif(ARCH STREQUAL "arm64")
    list(APPEND SOURCE ${MSVCRT_DIR}/except_arm64.c)
elseif(ARCH STREQUAL "riscv64")
    list(APPEND SOURCE
        ${MSVCRT_DIR}/except_riscv64.c
        ${MSVCRT_DIR}/fpu_riscv64.c)
elseif(ARCH STREQUAL "ppc" OR ARCH STREQUAL "loongarch64")
    list(APPEND SOURCE
        ${MSVCRT_DIR}/except_ppc.c
        ${MSVCRT_DIR}/fpu_${ARCH}.c)
endif()

if(MSVC)
    add_compile_options(/wd4090 /wd4146 /wd4164 /wd4267 /wd4723)
    if(ARCH STREQUAL "i386")
        list(APPEND ASM_SOURCE
            ${REACTOS_SOURCE_DIR}/dll/win32/msvcr90/i386/cpp_vtables.s
            ${MSVCRT_DIR}/i386/except_i386_asm.s
            ${MSVCRT_DIR}/i386/exception_ptr.s)
    elseif(ARCH STREQUAL "amd64")
        add_compile_options(/wd4334)
        list(APPEND ASM_SOURCE
            ${REACTOS_SOURCE_DIR}/dll/win32/msvcr90/amd64/cpp_vtables.s
            ${MSVCRT_DIR}/amd64/except_x86_64.s)
    elseif(ARCH STREQUAL "arm64")
        list(APPEND ASM_SOURCE
            ${REACTOS_SOURCE_DIR}/dll/win32/msvcr90/arm64/cpp_vtables.s
            ${MSVCRT_DIR}/arm64/except_arm64.s)
    endif()
endif()

if(ASM_SOURCE)
    add_asm_files(msvcr120_asm ${ASM_SOURCE})
endif()

if(ARCH STREQUAL "arm" AND CMAKE_C_COMPILER_ID STREQUAL "Clang")
    # FIXME: clang's ARM backend reads an undefined r6 in the inlined __except filter of execute_chore
    set_source_files_properties(${MSVCRT_DIR}/concurrency.c PROPERTIES COMPILE_OPTIONS "-fno-inline-functions")
endif()

add_library(msvcr120 MODULE
    ${SOURCE}
    ${msvcr120_asm}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/msvcr120_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/msvcr120.def)

if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    set_source_files_properties(${MSVCRT_DIR}/math.c PROPERTIES COMPILE_OPTIONS "-Wno-incompatible-library-redeclaration")
    set_property(SOURCE ${MSVCRT_DIR}/except.c APPEND PROPERTY COMPILE_OPTIONS -Wno-unused-variable -Wno-unused-function)
    set_property(SOURCE ${MSVCRT_DIR}/string.c APPEND PROPERTY COMPILE_OPTIONS -Wno-unused-function)
elseif(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    set_source_files_properties(${MSVCRT_DIR}/math.c PROPERTIES COMPILE_OPTIONS "-Wno-builtin-declaration-mismatch")
    set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/msvcr120_stubs.c PROPERTIES COMPILE_OPTIONS "-fno-builtin")
endif()

set_module_type(msvcr120 win32dll ENTRYPOINT DllMain 12)
target_link_libraries(msvcr120 crtmath dbgrpt vcruntime wine chkstk ${PSEH_LIB})
add_importlibs(msvcr120 ucrtbase kernel32 ntdll)
add_delay_importlibs(msvcr120 user32 advapi32)
add_dependencies(msvcr120 psdk asm)
add_cd_file(TARGET msvcr120 DESTINATION reactos/system32 FOR all)

add_library(msvcr120_implib EXCLUDE_FROM_ALL
    ${MSVCRT_DIR}/iob.c
    ${MSVCRT_DIR}/mathf.c
    ${MSVCRT_DIR}/onexit.c)
add_dependencies(msvcr120_implib psdk)
target_compile_definitions(libmsvcr120 INTERFACE _DLL __USE_CRTIMP)
target_link_libraries(libmsvcr120 INTERFACE msvcr120_implib)

