
add_executable(forfiles forfiles.c forfiles.rc)
set_module_type(forfiles win32cui UNICODE)
add_importlibs(forfiles lntcmd user32 msvcrt kernel32)
add_cd_file(TARGET forfiles DESTINATION reactos/system32 FOR all)
