# PROJECT:     LiberNT Resource Hub proxy driver
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the Resource Hub proxy driver
# COPYRIGHT:   Copyright 2026 LiberNT

add_library(rhproxy MODULE rhproxy.c rhproxy.rc)
set_module_type(rhproxy kernelmodedriver)
add_importlibs(rhproxy ntoskrnl hal)
add_cd_file(TARGET rhproxy DESTINATION reactos/system32/drivers FOR all)
add_driver_inf(rhproxy rhproxy.inf)
