list(APPEND SOURCE
    packet.c
    worker.c
    lwip_glue/input.c
    lwip_glue/ip6.c
    lwip_glue/ip6cfg.c
    lwip_glue/pool.c
    lwip_glue/random.c
    lwip_glue/runtime.c
    lwip_glue/corelock.c
    lwip_glue/wfpreceive.c
    lwip_glue/wfpsend.c
    ipv4/address.c
    ipv4/arp.c
    ipv4/checksum.c
    ipv4/icmp.c
    network/igmp.c
    ipv4/interface.c
    ipv4/selector.c
    ipv4/source.c
    ipv4/core.c
    ipv4/destination.c
    ipv4/fragment.c
    ipv4/loopback.c
    ipv4/neighbor.c
    network/pmtu.c
    stream/ports.c
    stream/path-mtu.c
    network/rdisc.c
    ipv4/input.c
    ipv4/route.c
    ipv4/route-control.c
    ipv4/utility.c
    ipv4/output.c
    ipv4/raw.c
    stream/data.c
    stream/endpoint.c
    stream/error.c
    stream/filter.c
    stream/handshake.c
    stream/inject.c
    stream/initial-rto.c
    stream/netif.c
    stream/requests.c
    stream/settings.c
    datagram/receive.c
    datagram/options.c
    datagram/udp.c)

add_library(ip OBJECT ${SOURCE})
target_compile_definitions(ip PRIVATE NDIS60 NDIS_LEGACY_DRIVER=1)
add_dependencies(ip bugcodes xdk)

target_link_libraries(ip lwipcore)
add_importlibs(lwipcore ntoskrnl)

target_include_directories(ip BEFORE
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE ${LWIP_INCLUDE_DIRS}
    PRIVATE ${LIBERNT_SOURCE_DIR}/drivers/network/tcpip/include)

add_pch(ip precomp.h SOURCE)
