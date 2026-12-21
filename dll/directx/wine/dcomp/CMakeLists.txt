spec2def(dcomp.dll dcomp.spec ADD_IMPORTLIB)

add_library(dcomp MODULE
    clock.c
    device.c
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/dcomp.def
    ${CMAKE_CURRENT_BINARY_DIR}/dcomp_stubs.c)

set_module_type(dcomp win32dll)
target_compile_definitions(dcomp PRIVATE __WINESRC__)
target_link_libraries(dcomp dx10guid uuid wine dwmkclient)
add_importlibs(dcomp win32u gdi32 user32 msvcrt kernel32 ntdll)
add_cd_file(TARGET dcomp DESTINATION reactos/system32 FOR all)
set_wine_module_FIXME(dcomp)
