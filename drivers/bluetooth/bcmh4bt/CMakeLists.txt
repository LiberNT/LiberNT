#
# PROJECT:     LiberNT Broadcom Bluetooth UART transport
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Broadcom H4 UART Bluetooth transport build rules
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
#

list(APPEND SOURCE
    bcmh4bt.c
    h4.c
    bcmfw.c
    bcmchip.c
    bcmchip.h
    bcmh4bt.h)

add_library(bcmh4bt MODULE ${SOURCE} bcmh4bt.rc)
set_module_type(bcmh4bt kmdfdriver)
target_link_libraries(bcmh4bt libcntpr ${PSEH_LIB})
add_importlibs(bcmh4bt ntoskrnl hal)
add_cd_file(TARGET bcmh4bt DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_driver_inf(bcmh4bt bcmh4bt.inf)
