
add_executable(getmac getmac.c getmac.rc)
set_module_type(getmac win32cui UNICODE)
add_importlibs(getmac lntcmd setupapi iphlpapi netapi32 ws2_32 advapi32 msvcrt kernel32)
add_cd_file(TARGET getmac DESTINATION reactos/system32 FOR all)
