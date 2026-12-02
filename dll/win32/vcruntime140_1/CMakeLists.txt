
set(MSVCRT_DIR ${REACTOS_SOURCE_DIR}/dll/win32/msvcrt)

get_property(INCLUDE_DIRS DIRECTORY . PROPERTY INCLUDE_DIRECTORIES)
list(REMOVE_ITEM INCLUDE_DIRS "${REACTOS_SOURCE_DIR}/sdk/include/crt")
set_property(DIRECTORY . PROPERTY INCLUDE_DIRECTORIES ${INCLUDE_DIRS})
include_directories(${MSVCRT_DIR}/include ${MSVCRT_DIR})
include_directories(BEFORE ${REACTOS_SOURCE_DIR}/sdk/include/wine)

add_definitions(
    -D_CRTIMP=
    -D_MSVCR_VER=140
    -DARRAY_SIZE=_countof)

spec2def(vcruntime140_1.dll vcruntime140_1.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    main.c
    ${MSVCRT_DIR}/except_arm64ec.c
    ${MSVCRT_DIR}/except_x86_64.c
    ${MSVCRT_DIR}/handler4.c
    ${CMAKE_CURRENT_BINARY_DIR}/vcruntime140_1_stubs.c)

add_library(vcruntime140_1 MODULE
    ${SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/vcruntime140_1.def)

set_module_type(vcruntime140_1 win32dll ENTRYPOINT DllMain 12)
target_link_libraries(vcruntime140_1 wine ${PSEH_LIB})
add_importlibs(vcruntime140_1 vcruntime140 ucrtbase kernel32 ntdll)
add_dependencies(vcruntime140_1 psdk)
add_cd_file(TARGET vcruntime140_1 DESTINATION reactos/system32 FOR all)
