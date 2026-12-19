
add_executable(takeown takeown.c takeown.rc)
set_module_type(takeown win32cui UNICODE)
add_importlibs(takeown lntcmd user32 advapi32 msvcrt kernel32)
add_cd_file(TARGET takeown DESTINATION reactos/system32 FOR all)
