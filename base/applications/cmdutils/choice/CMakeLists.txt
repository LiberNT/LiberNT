
add_executable(choice choice.c choice.rc)
set_module_type(choice win32cui UNICODE)
add_importlibs(choice lntcmd user32 msvcrt kernel32)
add_cd_file(TARGET choice DESTINATION reactos/system32 FOR all)
