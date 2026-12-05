
include_directories(BEFORE ${REACTOS_SOURCE_DIR}/sdk/include/wine)
add_definitions(-D__WINESRC__)

spec2def(vcomp110.dll vcomp110.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    ../vcomp/fork.c
    ../vcomp/main.c
    ${CMAKE_CURRENT_BINARY_DIR}/vcomp110_stubs.c)

add_library(vcomp110 MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/vcomp110.def)

set_module_type(vcomp110 win32dll)
target_link_libraries(vcomp110 wine)
add_importlibs(vcomp110 msvcrt kernel32 ntdll)
add_dependencies(vcomp110 psdk)
add_cd_file(TARGET vcomp110 DESTINATION reactos/system32 FOR all)
