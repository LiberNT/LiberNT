#
# PROJECT:     LiberNT Tegra display miniport
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the Tegra 3 display platform provider over the software GPU engine
# COPYRIGHT:   Copyright 2026 LiberNT
#

include(${REACTOS_SOURCE_DIR}/sdk/lib/drivers/softgpu/softgpu.cmake)
spec2def(tegradc.sys ${SOFTGPU_ENGINE_SPEC} ADD_IMPORTLIB)

add_softgpu_engine(tegradc_softgpu DEFINITIONS
    SOFTGPU_PLATFORM_ADAPTER_SERVICES=1)

list(APPEND SOURCE
    tegradc.c)

add_library(tegradc MODULE
    ${SOURCE}
    tegradc.rc
    ${CMAKE_CURRENT_BINARY_DIR}/tegradc.def)

set_module_type(tegradc kernelmodedriver)
target_link_libraries(tegradc tegradc_softgpu displib libcntpr ${PSEH_LIB})
add_importlibs(tegradc ntoskrnl hal)
add_pch(tegradc ${SOFTGPU_ENGINE_DIR}/softgpu.h "${SOURCE}")
add_cd_file(TARGET tegradc DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_driver_inf(tegradc tegradc.inf)
add_registry_inf(tegradc_reg.inf)
