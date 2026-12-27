
spec2def(wbemprox.dll wbemprox.spec)
add_rpcproxy_files(wbemprox_wbemcli.idl)

list(APPEND SOURCE
    builtin.c
    class.c
    diskimage.c
    main.c
    process.c
    qualifier.c
    query.c
    refresher_ros.c
    reg.c
    security.c
    service.c
    services.c
    sysrestore.c
    table.c
    wbemlocator.c
    wmiassoc.c
    wmibaseclass.c
    wmiclass.c
    wmidcpl.c
    wmievent.c
    wmieventquery.c
    wmimarshal.c
    wmimethod.c
    wmiobject.c
    wmipath.c
    wmiprocess.c
    wmiprocesslist.c
    wmiservicelist.c
    wminet.c
    wmireference.c
    wmiregistry.c
    wmisingleton.c
    wmistartup.c
    wmistore.c
    wmisvc.c)

BISON_TARGET(wql wql.y ${CMAKE_CURRENT_BINARY_DIR}/wql.tab.c)
if(MSVC)
    set_source_files_properties(builtin.c PROPERTIES COMPILE_FLAGS "/FIwbemprox_ros.h")
else()
    set_source_files_properties(builtin.c PROPERTIES COMPILE_FLAGS "-include wbemprox_ros.h")
endif()

set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/proxy.dlldata.c PROPERTIES
    COMPILE_DEFINITIONS "ENTRY_PREFIX=WbemproxProxy_;PROXY_DELEGATION;WINE_REGISTER_DLL")

add_library(wbemprox MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/wbemprox_wbemcli_p.c
    ${CMAKE_CURRENT_BINARY_DIR}/proxy.dlldata.c
    ${BISON_wql_OUTPUTS}
    wbemprox.rc
    ${CMAKE_CURRENT_BINARY_DIR}/wbemprox.def)

set_source_files_properties(wbemprox.rc PROPERTIES OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/wbemprox.rgs)
set_module_type(wbemprox win32dll)
target_compile_definitions(wbemprox PRIVATE __WINESRC__)
target_link_libraries(wbemprox uuid wine ${PSEH_LIB} wine_dll_register wine_dll_canunload oldnames)
add_importlibs(wbemprox winspool version virtdisk iphlpapi netapi32 setupapi oleaut32 ole32 advapi32 user32 gdi32 ws2_32 rpcrt4 msvcrt kernel32 ntdll)
add_cd_file(TARGET wbemprox DESTINATION reactos/system32/wbem FOR all)
set_wine_module(wbemprox)
