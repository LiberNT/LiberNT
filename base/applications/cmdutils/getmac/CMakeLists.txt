
include_directories(${REACTOS_SOURCE_DIR}/sdk/lib/cmdtool)

add_executable(getmac getmac.c getmac.rc)
set_module_type(getmac win32cui UNICODE)
target_link_libraries(getmac cmdtool)
add_importlibs(getmac setupapi iphlpapi netapi32 mpr ws2_32 advapi32 user32 msvcrt kernel32)
add_cd_file(TARGET getmac DESTINATION reactos/system32 FOR all)
