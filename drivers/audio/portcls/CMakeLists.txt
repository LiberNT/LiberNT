
spec2def(portcls.sys portcls.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    adapter.cpp
    automation.cpp
    dma.cpp
    format.cpp
    interrupt.cpp
    midi.cpp
    packet.cpp
    pin.cpp
    port.cpp
    power.cpp
    registry.cpp
    resource.cpp
    service.cpp
    topology.cpp
    uart.cpp
    util.cpp
    wavecyclic.cpp
    wavepci.cpp
    wavert.cpp
    portcls.rc
    port.hpp
    portcls.hpp)

add_library(portcls MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/portcls_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/portcls.def)

set_module_type(portcls kernelmodedriver ENTRYPOINT 0)
# A static table cannot hold the address of an imported routine in C++, and nobody runs constructors in the kernel
target_compile_definitions(portcls PRIVATE _KSDDK_)
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(portcls PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Werror=global-constructors>)
endif()
target_link_libraries(portcls stdunk libcntpr ${PSEH_LIB})
add_importlibs(portcls ks drmk ntoskrnl hal)
add_cd_file(TARGET portcls DESTINATION reactos/system32/drivers FOR all)
