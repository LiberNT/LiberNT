
add_definitions(-DLE)
spec2def(ws2_32.dll ws2_32.spec ADD_IMPORTLIB)

include_directories(
    inc
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/drivers
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/winsock)

add_library(ws2_32_inaddr STATIC src/inaddr.c)
add_dependencies(ws2_32_inaddr psdk)

list(APPEND SOURCE
    src/accept.c
    src/addrconv.c
    src/addrinfo.c
    src/addrinfoex.c
    src/async.c
    src/bhook.c
    src/connect.c
    src/connectby.c
    src/dcatalog.c
    src/dcatitem.c
    src/dllmain.c
    src/dprocess.c
    src/dprovide.c
    src/dsocket.c
    src/dthread.c
    src/dupsock.c
    src/enumprot.c
    src/event.c
    src/getproto.c
    src/getxbyxx.c
    src/ioctl.c
    src/nscatalo.c
    src/nscatent.c
    src/nspinstl.c
    src/nsprovid.c
    src/nsquery.c
    src/overlapped.c
    src/poll.c
    src/qos.c
    src/qshelpr.c
    src/rasdial.c
    src/recv.c
    src/rnr.c
    src/select.c
    src/send.c
    src/sockcall.c
    src/socket.c
    src/sockname.c
    src/sockopt.c
    src/spinstal.c
    src/sputil.c
    src/startup.c
    src/upcall.c
    src/wine.c
    src/wsautil.c
    inc/ws2_32.h)

add_library(ws2_32 MODULE
    ${SOURCE}
    ws2_32.rc
    ${CMAKE_CURRENT_BINARY_DIR}/ws2_32_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/ws2_32.def)

set_module_type(ws2_32 win32dll)
target_link_libraries(ws2_32 ${PSEH_LIB})
target_link_libraries(ws2_32 ws2help_static)
add_importlibs(ws2_32 advapi32 ws2help msvcrt kernel32 ntdll)
add_delay_importlibs(ws2_32 user32)
add_pch(ws2_32 inc/ws2_32.h SOURCE)
add_cd_file(TARGET ws2_32 DESTINATION libernt/system32 FOR all)
