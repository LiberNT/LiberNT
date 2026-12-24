
if(ARCH STREQUAL "i386")
    add_asm_files(ip_asm network/i386/checksum.S)
endif()

list(APPEND SOURCE
    lwip_glue/ip.c
    lwip_glue/ip6cfg.c
    lwip_glue/memory.c
    lwip_glue/sys_arch.c
    lwip_glue/tcp.c
    network/address.c
    ipv4/arp.c
    network/checksum.c
    network/icmp.c
    network/igmp.c
    network/interface.c
    ipv4/core.c
    ipv4/fragment.c
    network/loopback.c
    ipv4/neighbor.c
    network/pmtu.c
    network/ports.c
    network/rdisc.c
    ipv4/input.c
    ipv4/route.c
    network/routines.c
    ipv4/output.c
    transport/datagram/datagram.c
    transport/rawip/rawip.c
    transport/tcp/accept.c
    transport/tcp/event.c
    transport/tcp/if.c
    transport/tcp/tcp.c
    transport/udp/udp.c)

add_library(ip OBJECT ${SOURCE} ${ip_asm})
target_compile_definitions(ip PRIVATE NDIS60 NDIS_LEGACY_DRIVER=1)
add_dependencies(ip bugcodes xdk)

target_link_libraries(ip lwipcore)
add_importlibs(lwipcore ntoskrnl)

target_include_directories(ip BEFORE
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE ${LWIP_INCLUDE_DIRS}
    PRIVATE ${REACTOS_SOURCE_DIR}/drivers/network/tcpip/include)

add_pch(ip precomp.h SOURCE)
