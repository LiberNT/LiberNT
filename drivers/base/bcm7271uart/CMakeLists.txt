#
# PROJECT:     LiberNT Broadcom BCM7271 UART driver
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Broadcom BCM7271 UART driver build rules
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
#

add_library(bcm7271uart MODULE bcm7271uart.c bcm7271uart.rc)
set_module_type(bcm7271uart kmdfdriver)
target_link_libraries(bcm7271uart sercx2stubs libcntpr ${PSEH_LIB})
add_importlibs(bcm7271uart ntoskrnl hal)
add_cd_file(TARGET bcm7271uart DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_driver_inf(bcm7271uart bcm7271uart.inf)
