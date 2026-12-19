
add_executable(tzutil tzutil.c tzutil.rc)
set_module_type(tzutil win32cui UNICODE)
add_importlibs(tzutil lntcmd advapi32 msvcrt kernel32)
add_cd_file(TARGET tzutil DESTINATION reactos/system32 FOR all)
