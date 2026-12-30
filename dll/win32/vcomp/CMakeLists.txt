
include_directories(BEFORE ${REACTOS_SOURCE_DIR}/sdk/include/wine)
add_definitions(-D__WINESRC__)

spec2def(vcomp.dll vcomp.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    fork.c
    main.c
    ${CMAKE_CURRENT_BINARY_DIR}/vcomp_stubs.c)

add_library(vcomp MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/vcomp.def)

set_module_type(vcomp win32dll)
target_link_libraries(vcomp wine)
add_importlibs(vcomp msvcrt kernel32 ntdll)
add_dependencies(vcomp psdk)
add_cd_file(TARGET vcomp DESTINATION reactos/system32 FOR all)
