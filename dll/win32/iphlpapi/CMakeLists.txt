
include_directories(
    ${LIBERNT_SOURCE_DIR}/sdk/include/wine
    ${LIBERNT_SOURCE_DIR}/dll/win32/dhcpcsvc/include
    ${LIBERNT_SOURCE_DIR}/sdk/lib/tdilib)

spec2def(iphlpapi.dll iphlpapi.spec ADD_IMPORTLIB)

add_definitions(
    -D_CRT_NO_POSIX_ERROR_CODES)

list(APPEND NATIVE_SOURCE
    dhcp_reactos.c
    ifenum_reactos.c
    ipstats_reactos.c
    resinfo_reactos.c
    route_reactos.c
    iphlpapi_private.h)

add_library(iphlpapi_native STATIC ${NATIVE_SOURCE})
target_compile_definitions(iphlpapi_native PRIVATE UNICODE _UNICODE _DLL __USE_CRTIMP _CRT_DECLARE_NONSTDC_NAMES=1 _CRT_NONSTDC_NO_DEPRECATE)
target_link_libraries(iphlpapi_native wine tdilib)
add_pch(iphlpapi_native iphlpapi_private.h NATIVE_SOURCE)

list(APPEND SOURCE
    connectivityhint.c
    dnssettings.c
    icmp.c
    iferrors.c
    iphlpapi_reactos.c
    iphlpapi_main.c
    media.c
    netio_reactos.c
    stableaddress.c
    iphlpapi_private.h
    ${CMAKE_CURRENT_BINARY_DIR}/iphlpapi_stubs.c)

add_library(iphlpapi MODULE
    ${SOURCE}
    iphlpapi.rc
    iphlpapi.spec
    ${CMAKE_CURRENT_BINARY_DIR}/iphlpapi.def)

set_module_type(iphlpapi win32dll UNICODE)
target_link_libraries(iphlpapi iphlpapi_native wine tdilib uuid)
add_importlibs(iphlpapi dhcpcsvc dnsapi nsi advapi32 psapi ws2_32 msvcrt kernel32 ntdll)
add_cd_file(TARGET iphlpapi DESTINATION libernt/system32 FOR all)
