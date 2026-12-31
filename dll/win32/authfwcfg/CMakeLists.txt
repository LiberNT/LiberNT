
spec2def(authfwcfg.dll authfwcfg.spec)

list(APPEND SOURCE
    authfwcfg.c
    ${CMAKE_CURRENT_BINARY_DIR}/authfwcfg_stubs.c)

add_library(authfwcfg MODULE
    ${SOURCE}
    authfwcfg.rc
    ${CMAKE_CURRENT_BINARY_DIR}/authfwcfg.def)

set_module_type(authfwcfg win32dll UNICODE)
target_link_libraries(authfwcfg uuid)
add_importlibs(authfwcfg netsh ole32 oleaut32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET authfwcfg DESTINATION libernt/system32 FOR all)
