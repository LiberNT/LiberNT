#
# PROJECT:     LiberNT Virtual Drive Enumerator
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Build rules of the virtual drive root bus
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
#

add_library(vdrvroot MODULE vdrvroot.c vdrvroot.rc)
set_module_type(vdrvroot kernelmodedriver)
add_importlibs(vdrvroot ntoskrnl hal)
add_cd_file(TARGET vdrvroot DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_registry_inf(vdrvroot_reg.inf)
add_driver_inf(vdrvroot vdrvroot.inf)
