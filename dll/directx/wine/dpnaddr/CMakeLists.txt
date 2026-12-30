
spec2def(dpnaddr.dll dpnaddr.spec)

list(APPEND SOURCE
    ${CMAKE_CURRENT_BINARY_DIR}/dpnaddr_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/dpnaddr.def)

add_library(dpnaddr MODULE ${SOURCE} version.rc)
set_module_type(dpnaddr win32dll)
target_compile_definitions(dpnaddr PRIVATE __WINESRC__)
target_link_libraries(dpnaddr wine)
add_importlibs(dpnaddr msvcrt kernel32 ntdll)
add_cd_file(TARGET dpnaddr DESTINATION reactos/system32 FOR all)
set_wine_module(dpnaddr)
