
add_definitions(-D__WINESRC__)
include_directories(${LIBERNT_SOURCE_DIR}/sdk/lib/evtlib)
add_message_headers(UNICODE RESOURCE_ONLY eventlevels.mc)
spec2def(wevtapi.dll wevtapi.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    main.c
    archive.c
    bookmark.c
    bookmarkapi.c
    channelconfig.c
    eventdoc.c
    eventfilter.c
    eventname.c
    eventquery.c
    eventrender.c
    logapi.c
    logfile.c
    publisher.c
    queryrules.c
    querystatus.c
    subscription.c
    tagreader.c
    textwriter.c
    ${CMAKE_CURRENT_BINARY_DIR}/eventlevels.rc
    ${CMAKE_CURRENT_BINARY_DIR}/wevtapi_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/wevtapi.def)

add_library(wevtapi MODULE ${SOURCE})
add_dependencies(wevtapi eventlevels_message_resources)
set_module_type(wevtapi win32dll)
target_link_libraries(wevtapi wine)
add_importlibs(wevtapi advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET wevtapi DESTINATION libernt/system32 FOR all)
set_wine_module(wevtapi)

if(MSVC)
    remove_target_compile_option(wevtapi "/we4312")
endif()
