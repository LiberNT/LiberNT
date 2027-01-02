
include_directories(${SHIMLIB_DIR})

#add_definitions(-DSDBAPI_DEBUG_ALLOC)

spec2def(apphelp.dll apphelp.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    apphelp.c
    dbgheap.c
    hsdb.c
    layer.c
    sdbapi.c
    sdbfileattr.c
    sdbread.c
    sdbstringtable.c
    sdbwrite.c
    shimeng.c
    apphelp.spec
    ${CMAKE_CURRENT_BINARY_DIR}/apphelp_stubs.c)

list(APPEND HEADERS
    apphelp.h
    layer.h
    sdbpapi.h
    sdbstringtable.h
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/appcompat/sdbtagid.h
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/appcompat/sdbtypes.h
    sdbwrite.h
    shimeng.h)

add_library(apphelp MODULE
    ${SOURCE}
    ${HEADERS}
    apphelp.rc
    ${CMAKE_CURRENT_BINARY_DIR}/apphelp.def)

set_module_type(apphelp win32dll UNICODE ENTRYPOINT DllMain 12)
add_delay_importlibs(apphelp version)
add_importlibs(apphelp kernel32 ntdll)
add_cd_file(TARGET apphelp DESTINATION libernt/system32 FOR all)
