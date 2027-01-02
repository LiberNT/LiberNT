spec2def(dcomp.dll dcomp.spec ADD_IMPORTLIB)

add_library(dcomp MODULE
    clock.c
    composition.c
    device.c
    expression.c
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/dcomp.def
    ${CMAKE_CURRENT_BINARY_DIR}/dcomp_stubs.c)

add_idl_reg_scripts(dcomp winrt classes.idl)
set_module_type(dcomp win32dll)
target_compile_definitions(dcomp PRIVATE __WINESRC__)
target_link_libraries(dcomp dx10guid uuid wine dwmkclient)
add_importlibs(dcomp combase d3d11 win32u gdi32 user32 msvcrt kernel32 ntdll)
add_cd_file(TARGET dcomp DESTINATION libernt/system32 FOR all)
set_wine_module_FIXME(dcomp)
