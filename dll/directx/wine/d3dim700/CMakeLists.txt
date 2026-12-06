
spec2def(d3dim700.dll d3dim700.spec)

list(APPEND SOURCE
    ${CMAKE_CURRENT_BINARY_DIR}/d3dim700_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/d3dim700.def)

add_library(d3dim700 MODULE ${SOURCE} version.rc)
set_module_type(d3dim700 win32dll)
target_compile_definitions(d3dim700 PRIVATE __WINESRC__)
target_link_libraries(d3dim700 wine)
add_importlibs(d3dim700 msvcrt kernel32 ntdll)
add_cd_file(TARGET d3dim700 DESTINATION reactos/system32 FOR all)
set_wine_module(d3dim700)
