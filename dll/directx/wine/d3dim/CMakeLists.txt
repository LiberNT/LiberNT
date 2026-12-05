
spec2def(d3dim.dll d3dim.spec)

list(APPEND SOURCE
    ${CMAKE_CURRENT_BINARY_DIR}/d3dim_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/d3dim.def)

add_library(d3dim MODULE ${SOURCE} version.rc)
set_module_type(d3dim win32dll)
target_compile_definitions(d3dim PRIVATE __WINESRC__)
target_link_libraries(d3dim wine)
add_importlibs(d3dim msvcrt kernel32 ntdll)
add_cd_file(TARGET d3dim DESTINATION reactos/system32 FOR all)
set_wine_module(d3dim)
