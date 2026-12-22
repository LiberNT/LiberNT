add_executable(systeminfo systeminfo.c systeminfo.rc)
set_module_type(systeminfo win32cui UNICODE)
add_importlibs(systeminfo advapi32 iphlpapi msvcrt psapi user32 kernel32 ntdll)
add_cd_file(TARGET systeminfo DESTINATION reactos/system32 FOR all)
