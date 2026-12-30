
set(MSVCP90_DIR ${REACTOS_SOURCE_DIR}/dll/win32/msvcp90)
include_directories(BEFORE ${REACTOS_SOURCE_DIR}/sdk/include/wine)
include_directories(${MSVCP90_DIR})

add_definitions(-D_MSVCR_VER=120 -D_MSVCP_VER=120 -D__WINESRC__ -D_CRT_DECLARE_NONSTDC_NAMES=1)
add_compile_options("$<$<COMPILE_LANGUAGE:C>:-includestdlib.h>" "$<$<COMPILE_LANGUAGE:C>:-include${REACTOS_SOURCE_DIR}/dll/win32/msvcp140/msvcp140_crt.h>")

spec2def(msvcp120.dll msvcp120.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    ${MSVCP90_DIR}/details.c
    ${MSVCP90_DIR}/exception.c
    ${MSVCP90_DIR}/ios.c
    ${MSVCP90_DIR}/locale.c
    ${MSVCP90_DIR}/math.c
    ${MSVCP90_DIR}/memory.c
    ${MSVCP90_DIR}/misc.c
    ${MSVCP90_DIR}/msvcp_main.c
    ${MSVCP90_DIR}/string.c
    ${CMAKE_CURRENT_BINARY_DIR}/msvcp120_stubs.c)

if(MSVC)
    add_compile_options(/wd4146 /wd4267 /wd4305)
    if(ARCH STREQUAL "i386")
        add_definitions(-D__ASM_USE_THISCALL_WRAPPER -D__ASM_EXTERN_THISCALL_WRAPPER)
        list(APPEND ASM_SOURCE
            ${MSVCP90_DIR}/i386/cpp_vtables.s
            ${MSVCP90_DIR}/i386/thiscall.s)
    elseif(ARCH STREQUAL "amd64")
        list(APPEND ASM_SOURCE
            ${MSVCP90_DIR}/amd64/cpp_vtables.s)
    elseif(ARCH STREQUAL "arm64")
        list(APPEND ASM_SOURCE
            ${MSVCP90_DIR}/arm64/cpp_vtables.s)
    endif()
    add_asm_files(msvcp120_asm ${ASM_SOURCE})
    list(APPEND SOURCE ${msvcp120_asm})
endif()

add_library(msvcp120 MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/msvcp120.def)

set_module_type(msvcp120 win32dll ENTRYPOINT DllMain 12)
target_link_libraries(msvcp120 wine ${PSEH_LIB})
add_importlibs(msvcp120 msvcr120 kernel32 ntdll)
add_dependencies(msvcp120 psdk)
add_cd_file(TARGET msvcp120 DESTINATION reactos/system32 FOR all)
