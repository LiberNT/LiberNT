
spec2def(dpnlobby.dll dpnlobby.spec)

list(APPEND SOURCE
    ${CMAKE_CURRENT_BINARY_DIR}/dpnlobby_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/dpnlobby.def)

add_library(dpnlobby MODULE ${SOURCE} version.rc)
set_module_type(dpnlobby win32dll)
target_compile_definitions(dpnlobby PRIVATE __WINESRC__)
target_link_libraries(dpnlobby wine)
add_importlibs(dpnlobby msvcrt kernel32 ntdll)
add_cd_file(TARGET dpnlobby DESTINATION reactos/system32 FOR all)
set_wine_module(dpnlobby)
