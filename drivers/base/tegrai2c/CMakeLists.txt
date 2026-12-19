#
# PROJECT:     LiberNT Tegra I2C driver
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Tegra I2C driver build rules
# COPYRIGHT:   Copyright 2026 LiberNT
#

add_library(tegrai2c MODULE tegrai2c.c tegrai2c.rc)
set_module_type(tegrai2c kmdfdriver)
target_link_libraries(tegrai2c spbcxstubs libcntpr ${PSEH_LIB})
add_importlibs(tegrai2c ntoskrnl hal)
add_cd_file(TARGET tegrai2c DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_driver_inf(tegrai2c tegrai2c.inf)
