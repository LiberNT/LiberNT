
include_directories( ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl)
add_rpc_files(client ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl/wlansvc.idl)
add_custom_target(wlanapi_wlansvc_c_header DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/wlansvc_c.h)
spec2def(wlanapi.dll wlanapi.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    main.c
    profile.c
    notification.c
    wlanapi_local.h
    ${CMAKE_CURRENT_BINARY_DIR}/wlanapi_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/wlanapi.def
    ${CMAKE_CURRENT_BINARY_DIR}/wlansvc_c.c)

add_library(wlanapi MODULE ${SOURCE})
set_module_type(wlanapi win32dll)
target_link_libraries(wlanapi wine ${PSEH_LIB})
add_importlibs(wlanapi rpcrt4 msvcrt kernel32 ntdll)
add_cd_file(TARGET wlanapi DESTINATION libernt/system32 FOR all)
