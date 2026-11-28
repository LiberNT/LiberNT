
include_directories(BEFORE ${REACTOS_SOURCE_DIR}/sdk/include/wine)
add_definitions(-D__WINESRC__)

spec2def(vcomp100.dll vcomp100.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    ../vcomp/fork.c
    ../vcomp/main.c
    ${CMAKE_CURRENT_BINARY_DIR}/vcomp100_stubs.c)

add_library(vcomp100 MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/vcomp100.def)

set_module_type(vcomp100 win32dll)
target_link_libraries(vcomp100 wine)
add_importlibs(vcomp100 msvcrt kernel32 ntdll)
add_dependencies(vcomp100 psdk)
add_cd_file(TARGET vcomp100 DESTINATION reactos/system32 FOR all)
