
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

spec2def(tcpip.sys tcpip.spec)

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
    tcpip/main.c
    tcpip/ninfo.c
    tcpip/proto.c
    tcpip/tinfo.c
    tcpip/wait.c
    include/lwip/precomp.h)

add_library(tcpip MODULE
    ${SOURCE}
    tcpip.rc
    ${CMAKE_CURRENT_BINARY_DIR}/tcpip.def)

target_include_directories(tcpip BEFORE
    PRIVATE ${LWIP_INCLUDE_DIRS}
    PRIVATE include)

if(ARCH STREQUAL "arm64" AND MSVC)
    add_asm_files(tcpip_arm64_asm tcpip/arm64/chksum.S)
    target_sources(tcpip PRIVATE ${tcpip_arm64_asm})
elseif(ARCH STREQUAL "arm64")
    target_sources(tcpip PRIVATE tcpip/arm64/chksum.S)
else()
    target_sources(tcpip PRIVATE tcpip/chksum.c)
endif()

target_link_libraries(tcpip ip ${PSEH_LIB})
set_module_type(tcpip kernelmodedriver)
add_importlibs(tcpip ndis netio ntoskrnl hal cng)
add_pch(tcpip include/lwip/precomp.h SOURCE)
add_cd_file(TARGET tcpip DESTINATION reactos/system32/drivers FOR all)
add_registry_inf(tcpip_reg.inf)
