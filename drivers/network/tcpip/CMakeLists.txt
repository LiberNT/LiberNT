
set(LWIP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/lwip)
set(LWIP_INCLUDE_DIRS
    ${LWIP_DIR}/src/include
    ${CMAKE_CURRENT_SOURCE_DIR}/include/lwip
)
include(${LWIP_DIR}/src/Filelists.cmake)
add_dependencies(lwipcore xdk)
if(ARCH STREQUAL "arm64")
    target_compile_definitions(lwipcore PRIVATE LWIP_CHKSUM=tcpip_chksum)
endif()
add_subdirectory(ip)

add_definitions(
    -DNDIS60
    -DNDIS_LEGACY_DRIVER=1
    -D_NTDRIVER_)

list(APPEND SOURCE
    chew/workqueue.c
    datalink/lan.c
    tcpip/ainfo.c
    tcpip/buffer.c
    tcpip/cinfo.c
    tcpip/dispatch.c
    tcpip/echoreply.c
    tcpip/fileobjs.c
    tcpip/icmp.c
    tcpip/iinfo.c
    tcpip/info.c
    tcpip/lock.c
    tcpip/ninfo.c
    tcpip/proto.c
    tcpip/tinfo.c
    tcpip/wait.c
    include/precomp.h)

add_library(inet_compat OBJECT ${SOURCE})
target_include_directories(inet_compat BEFORE
    PRIVATE include ${LWIP_INCLUDE_DIRS})

if(ARCH STREQUAL "arm64" AND MSVC)
    add_asm_files(tcpip_arm64_asm tcpip/arm64/chksum.S)
    target_sources(inet_compat PRIVATE ${tcpip_arm64_asm})
elseif(ARCH STREQUAL "arm64")
    target_sources(inet_compat PRIVATE tcpip/arm64/chksum.S)
else()
    target_sources(inet_compat PRIVATE tcpip/chksum.c)
endif()

add_dependencies(inet_compat xdk bugcodes)
add_pch(inet_compat include/precomp.h SOURCE)
