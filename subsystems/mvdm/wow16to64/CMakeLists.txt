
spec2def(wow16to64.dll wow16to64.spec ADD_IMPORTLIB)

include_directories(
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/libs/fast486
    ${REACTOS_SOURCE_DIR}/sdk/lib/x86jit)

add_library(wow16to64 MODULE
    wow16to64.c
    wow16to64.h
    ${CMAKE_CURRENT_BINARY_DIR}/wow16to64.def)

set_module_type(wow16to64 win32dll)
target_link_libraries(wow16to64 x86jit fast486)
add_importlibs(wow16to64 user32 gdi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET wow16to64 DESTINATION reactos/system32 FOR all)
