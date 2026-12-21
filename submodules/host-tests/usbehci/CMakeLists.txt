# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     EHCI integrated transaction translator register layout host regression test
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(usbehci_tdi_layout test.c)
target_include_directories(usbehci_tdi_layout PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/drivers/usb/usbehci)
target_compile_options(usbehci_tdi_layout PRIVATE -Wall -Wextra)
add_test(NAME usbehci.tdi_layout COMMAND usbehci_tdi_layout)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/eecp.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/usb/usbehci/usbehci.c FUNCTIONS EHCI_GetOffsetEECP)
add_executable(usbehci_eecp eecp.c ${CMAKE_CURRENT_BINARY_DIR}/eecp.h)
target_include_directories(usbehci_eecp PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/drivers/usb/usbehci)
target_compile_options(usbehci_eecp PRIVATE -Wall -Wextra)
add_test(NAME usbehci.eecp COMMAND usbehci_eecp)
