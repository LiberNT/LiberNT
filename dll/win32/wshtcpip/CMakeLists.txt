
spec2def(wshtcpip.dll wshtcpip.spec)

list(APPEND SOURCE
    interfaces.c
    helper.c
    wshtcpip.rc
    ${CMAKE_CURRENT_BINARY_DIR}/wshtcpip.def)

add_library(wshtcpip MODULE ${SOURCE})
set_module_type(wshtcpip win32dll UNICODE)
target_link_libraries(wshtcpip ${PSEH_LIB})
add_delay_importlibs(wshtcpip iphlpapi)
add_importlibs(wshtcpip ws2_32 msvcrt kernel32 ntdll)
add_cd_file(TARGET wshtcpip DESTINATION libernt/system32 FOR all)
