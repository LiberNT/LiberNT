
include_directories(BEFORE ${REACTOS_SOURCE_DIR}/sdk/include/wine)
add_definitions(-D__WINESRC__)

spec2def(vcomp90.dll vcomp90.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    ${CMAKE_CURRENT_BINARY_DIR}/vcomp90_stubs.c)

add_library(vcomp90 MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/vcomp90.def)

set_module_type(vcomp90 win32dll)
target_link_libraries(vcomp90 wine)
add_importlibs(vcomp90 msvcrt kernel32 ntdll)
add_dependencies(vcomp90 psdk)
add_cd_file(TARGET vcomp90 DESTINATION reactos/system32 FOR all)
