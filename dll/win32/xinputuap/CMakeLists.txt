
spec2def(xinputuap.dll xinputuap.spec)

list(APPEND SOURCE
    ../xinput1_3/hidpad.c
    ../xinput1_3/main.c
    ${CMAKE_CURRENT_BINARY_DIR}/xinputuap_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/xinputuap.def)

add_library(xinputuap MODULE ${SOURCE} version.rc)
set_module_type(xinputuap win32dll)
target_compile_definitions(xinputuap PRIVATE __WINESRC__)
target_link_libraries(xinputuap wine)
add_importlibs(xinputuap hid setupapi advapi32 user32 msvcrt kernel32 ntdll)
add_cd_file(TARGET xinputuap DESTINATION libernt/system32 FOR all)
set_wine_module(xinputuap)
