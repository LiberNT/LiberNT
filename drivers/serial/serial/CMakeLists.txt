# PROJECT:     LiberNT serial driver
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     PnP serial port driver
# COPYRIGHT:   Copyright 2026 LiberNT

add_library(serial MODULE
    control.c
    device.c
    engine.c
    queue.c
    uart.c
    version.rc)

set_module_type(serial kernelmodedriver)
add_importlibs(serial ntoskrnl hal)
add_cd_file(TARGET serial DESTINATION reactos/system32/drivers FOR all)
