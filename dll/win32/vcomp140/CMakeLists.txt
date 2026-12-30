
include_directories(BEFORE ${REACTOS_SOURCE_DIR}/sdk/include/wine)
add_definitions(-D__WINESRC__)

spec2def(vcomp140.dll vcomp140.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    ../vcomp/fork.c
    ../vcomp/main.c
    ${CMAKE_CURRENT_BINARY_DIR}/vcomp140_stubs.c)

add_library(vcomp140 MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/vcomp140.def)

set_module_type(vcomp140 win32dll)
target_link_libraries(vcomp140 wine)
add_importlibs(vcomp140 msvcrt kernel32 ntdll)
add_dependencies(vcomp140 psdk)
add_cd_file(TARGET vcomp140 DESTINATION reactos/system32 FOR all)
