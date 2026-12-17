spec2def(streamci.dll streamci.spec)

add_library(streamci MODULE
    streamci.c
    streamci.rc
    ${CMAKE_CURRENT_BINARY_DIR}/streamci.def)

set_module_type(streamci win32dll)
add_importlibs(streamci setupapi ole32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET streamci DESTINATION reactos/system32 FOR all)
