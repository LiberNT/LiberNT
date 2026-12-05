
include_directories(BEFORE ${REACTOS_SOURCE_DIR}/sdk/include/wine)
add_definitions(-D__WINESRC__)

spec2def(vcomp120.dll vcomp120.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    ../vcomp/fork.c
    ../vcomp/main.c
    ${CMAKE_CURRENT_BINARY_DIR}/vcomp120_stubs.c)

add_library(vcomp120 MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/vcomp120.def)

set_module_type(vcomp120 win32dll)
target_link_libraries(vcomp120 wine)
add_importlibs(vcomp120 msvcrt kernel32 ntdll)
add_dependencies(vcomp120 psdk)
add_cd_file(TARGET vcomp120 DESTINATION reactos/system32 FOR all)
