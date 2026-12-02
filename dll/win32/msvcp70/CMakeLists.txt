
set(MSVCP90_DIR ${REACTOS_SOURCE_DIR}/dll/win32/msvcp90)
include_directories(BEFORE ${REACTOS_SOURCE_DIR}/sdk/include/wine)
include_directories(${MSVCP90_DIR})

add_definitions(-D_MSVCR_VER=70 -D_MSVCP_VER=70 -D__WINESRC__)

spec2def(msvcp70.dll msvcp70.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    ${MSVCP90_DIR}/exception.c
    ${MSVCP90_DIR}/ios.c
    ${MSVCP90_DIR}/locale.c
    ${MSVCP90_DIR}/math.c
    ${MSVCP90_DIR}/memory.c
    ${MSVCP90_DIR}/misc.c
    ${MSVCP90_DIR}/msvcp_main.c
    ${MSVCP90_DIR}/string.c
    ${CMAKE_CURRENT_BINARY_DIR}/msvcp70_stubs.c)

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
    add_asm_files(msvcp70_asm ${ASM_SOURCE})
    list(APPEND SOURCE ${msvcp70_asm})
endif()

add_library(msvcp70 MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/msvcp70.def)

set_module_type(msvcp70 win32dll ENTRYPOINT DllMain 12)
target_link_libraries(msvcp70 wine ${PSEH_LIB})
add_importlibs(msvcp70 msvcr70 kernel32 ntdll)
add_dependencies(msvcp70 psdk)
add_cd_file(TARGET msvcp70 DESTINATION reactos/system32 FOR all)
