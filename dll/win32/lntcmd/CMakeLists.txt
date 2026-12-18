
spec2def(lntcmd.dll lntcmd.spec ADD_IMPORTLIB)

add_library(lntcmd MODULE
    lntcmd.c
    lntcmd.rc
    ${CMAKE_CURRENT_BINARY_DIR}/lntcmd.def)
set_module_type(lntcmd win32dll UNICODE)
add_importlibs(lntcmd user32 msvcrt kernel32)
add_delay_importlibs(lntcmd mpr)
add_cd_file(TARGET lntcmd DESTINATION reactos/system32 FOR all)
