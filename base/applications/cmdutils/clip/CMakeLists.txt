
add_executable(clip clipboard.c clip.rc)
set_module_type(clip win32cui UNICODE)
add_importlibs(clip lntcmd advapi32 user32 msvcrt kernel32)
add_cd_file(TARGET clip DESTINATION libernt/system32 FOR all)
