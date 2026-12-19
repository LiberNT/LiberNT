
add_executable(setx setx.c setx.rc)
set_module_type(setx win32cui UNICODE)
add_importlibs(setx lntcmd user32 advapi32 msvcrt kernel32)
add_cd_file(TARGET setx DESTINATION reactos/system32 FOR all)
