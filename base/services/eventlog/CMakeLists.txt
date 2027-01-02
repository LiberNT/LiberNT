
include_directories(
    ${LIBERNT_SOURCE_DIR}/sdk/lib/evtlib
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/subsys
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl
    ${CMAKE_CURRENT_BINARY_DIR})

add_rpc_files(server ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl/eventlogrpc.idl)

# Named so the host-native eventlog test can order its build against this generated header
add_custom_target(eventlog_eventlogrpc_s_header DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/eventlogrpc_s.h)
spec2def(wevtsvc.dll wevtsvc.spec)

list(APPEND SOURCE
    access.c
    eventlog.c
    eventsource.c
    logport.c
    newsource.c
    notify.c
    rpc.c
    file.c
    eventlog.h
    ${CMAKE_CURRENT_BINARY_DIR}/eventlogrpc_s.c)

add_library(wevtsvc MODULE ${SOURCE} eventlog.rc ${CMAKE_CURRENT_BINARY_DIR}/wevtsvc.def)
add_pch(wevtsvc eventlog.h SOURCE)

if(NOT MSVC)
    target_link_libraries(wevtsvc ${PSEH_LIB})
endif()

set_module_type(wevtsvc win32dll UNICODE)
target_link_libraries(wevtsvc evtlib)
add_importlibs(wevtsvc advapi32 rpcrt4 msvcrt kernel32 ntdll)
add_cd_file(TARGET wevtsvc DESTINATION libernt/system32 FOR all)
