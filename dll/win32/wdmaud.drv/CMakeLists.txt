
spec2def(wdmaud.drv wdmaud.spec)

add_library(wdmaud.drv MODULE
    device.c
    midi.c
    wdmaud.c
    wdmaud.rc
    ${CMAKE_CURRENT_BINARY_DIR}/wdmaud.def)

set_module_type(wdmaud.drv win32dll UNICODE)
set_target_properties(wdmaud.drv PROPERTIES SUFFIX "")
add_importlibs(wdmaud.drv winmm setupapi ksuser advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET wdmaud.drv DESTINATION reactos/system32 FOR all)
