
add_executable(wlanapi_apitest wlanapi.c adapter.c ihv.c profilekey.c profileorder.c recovery.c
    autoswitch.c iftable.c scanrace.c vwifi.c wlanscan.c testlist.c)
set_module_type(wlanapi_apitest win32cui)
target_link_libraries(wlanapi_apitest pseh)
add_importlibs(wlanapi_apitest wlanapi iphlpapi setupapi newdev advapi32 msvcrt kernel32)
add_rostests_file(TARGET wlanapi_apitest)
