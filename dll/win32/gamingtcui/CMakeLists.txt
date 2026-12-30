
spec2def(gamingtcui.dll gamingtcui.spec)

list(APPEND SOURCE
    gamingtcui_main.c
    ${CMAKE_CURRENT_BINARY_DIR}/gamingtcui_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/gamingtcui.def)

add_library(gamingtcui MODULE ${SOURCE})
set_module_type(gamingtcui win32dll)
target_compile_definitions(gamingtcui PRIVATE __WINESRC__)
target_link_libraries(gamingtcui wine)
add_importlibs(gamingtcui msvcrt kernel32 ntdll)
add_cd_file(TARGET gamingtcui DESTINATION reactos/system32 FOR all)
set_wine_module(gamingtcui)
