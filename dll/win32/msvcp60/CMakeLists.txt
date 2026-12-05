
set(MSVCP90_DIR ${REACTOS_SOURCE_DIR}/dll/win32/msvcp90)
include_directories(BEFORE ${REACTOS_SOURCE_DIR}/sdk/include/wine)
include_directories(${MSVCP90_DIR})

add_definitions(-D_MSVCR_VER=0 -D_MSVCP_VER=60 -D__WINESRC__)

spec2def(msvcp60.dll msvcp60.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    ${MSVCP90_DIR}/exception.c
    ios.c
    ${MSVCP90_DIR}/locale.c
    main.c
    ${MSVCP90_DIR}/math.c
    ${MSVCP90_DIR}/memory.c
    ${MSVCP90_DIR}/misc.c
    string.c
    ${CMAKE_CURRENT_BINARY_DIR}/msvcp60_stubs.c)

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
    add_asm_files(msvcp60_asm ${ASM_SOURCE})
    list(APPEND SOURCE ${msvcp60_asm})
endif()

add_library(msvcp60 MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/msvcp60.def)

set_module_type(msvcp60 win32dll ENTRYPOINT DllMain 12)
target_link_libraries(msvcp60 wine ${PSEH_LIB})
add_importlibs(msvcp60 msvcrt kernel32 ntdll)
add_dependencies(msvcp60 psdk)
add_cd_file(TARGET msvcp60 DESTINATION reactos/system32 FOR all)
