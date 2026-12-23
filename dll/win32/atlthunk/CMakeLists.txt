
spec2def(atlthunk.dll atlthunk.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    atlthunk.c
    ${CMAKE_CURRENT_BINARY_DIR}/atlthunk_stubs.c)

add_library(atlthunk MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/atlthunk.def)

set_module_type(atlthunk win32dll)
target_link_libraries(atlthunk wine)
add_importlibs(atlthunk msvcrt kernel32 ntdll)
add_cd_file(TARGET atlthunk DESTINATION reactos/system32 FOR all)
set_wine_module_FIXME(atlthunk) # CORE-5743: No ARRAY_SIZE macro
