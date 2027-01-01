# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     EHCI integrated transaction translator register layout host regression test
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME usbehci.tdi_layout SOURCE test.c COMPONENT usbohci INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/usb/usbehci)
