add_executable(hvpci hvpci.c hvpci.rc)
set_module_type(hvpci win32cui UNICODE)
add_importlibs(hvpci setupapi advapi32 msvcrt kernel32)
add_cd_file(TARGET hvpci DESTINATION reactos/system32 FOR all)
