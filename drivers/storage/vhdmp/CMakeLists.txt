#
# PROJECT:     LiberNT VHD Loopback Controller
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Build rules of the ISO, VHD and VHDX image controller
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
#

add_library(vhdmp MODULE vhdmp.c image.c scsi.c vhdmp.rc)
set_module_type(vhdmp kernelmodedriver)
target_link_libraries(vhdmp wdmsec ${PSEH_LIB})
add_importlibs(vhdmp ntoskrnl hal)
add_cd_file(TARGET vhdmp DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_registry_inf(vhdmp_reg.inf)
add_driver_inf(vhdmp vhdmp.inf)
