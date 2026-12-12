
add_definitions(-DDIRECTINPUT_VERSION=0x0800 -D_USE_MATH_DEFINES)
spec2def(pid.dll pid.spec)

add_library(pid MODULE
    pid.c
    pid.rc
    ${CMAKE_CURRENT_BINARY_DIR}/pid.def)
add_idl_reg_scripts(pid registry pid_classes.idl)

set_module_type(pid win32dll)
target_link_libraries(pid dxguid uuid wine wine_dll_register wine_dll_canunload)
add_importlibs(pid hid ole32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET pid DESTINATION reactos/system32 FOR all)
set_wine_module_FIXME(pid)
