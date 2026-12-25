# PROJECT:     LiberNT TCP/IP protocol driver
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the dual-stack transport driver
# COPYRIGHT:   Copyright 2026 LiberNT

spec2def(tcpip.sys tcpip.spec)

add_library(tcpip MODULE
    control.c
    adapter.c
    ethernet.c
    echo.c
    requests.c
    ioctl.c
    bindings.c
    entities.c
    tables.c
    links.c
    providers.c
    neighbors.c
    socket_options.c
    multicast.c
    driver.c
    endpoint.c
    mptcp.c
    mptcp_cng.c
    mptcp_wire.c
    mptcp_tcp.c
    mptcp_paths.c
    exports.c
    tcpip.rc
    ${CMAKE_CURRENT_BINARY_DIR}/tcpip.def)

set(port "${CMAKE_CURRENT_SOURCE_DIR}/../tcpip")
target_include_directories(tcpip BEFORE PRIVATE
    "${port}/lwip/src/include"
    "${port}/include"
    "${port}/include/lwip")
target_compile_definitions(tcpip PRIVATE NDIS60 NDIS_LEGACY_DRIVER=1 _NTDRIVER_)
if(ARCH STREQUAL "arm64" AND MSVC)
    add_asm_files(tcpip_arm64_asm "${port}/tcpip/arm64/chksum.S")
    target_sources(tcpip PRIVATE ${tcpip_arm64_asm})
elseif(ARCH STREQUAL "arm64")
    target_sources(tcpip PRIVATE "${port}/tcpip/arm64/chksum.S")
else()
    target_sources(tcpip PRIVATE "${port}/tcpip/chksum.c")
endif()

target_sources(tcpip PRIVATE "${port}/tcpip/echoreply.c")
add_dependencies(tcpip xdk bugcodes)
target_link_libraries(tcpip ip wdmsec ${PSEH_LIB})
set_module_type(tcpip kernelmodedriver)
add_importlibs(tcpip ndis netio ntoskrnl hal cng)
add_cd_file(TARGET tcpip DESTINATION reactos/system32/drivers FOR all)
add_registry_inf(tcpip_reg.inf)
