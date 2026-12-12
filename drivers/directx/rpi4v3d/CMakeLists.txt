# PROJECT:     LiberNT BCM2711 V3D
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Build the Pi 4 V3D WDDM miniport
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

add_library(rpi4v3d MODULE wddm.c wddm_hw.c wddm_segment.c v3dres.c rpi4v3d.rc)
set_module_type(rpi4v3d kernelmodedriver)
target_link_libraries(rpi4v3d displib fdtdrv)
add_importlibs(rpi4v3d rpimbox ntoskrnl hal)
add_cd_file(TARGET rpi4v3d DESTINATION reactos/system32/drivers FOR all)
add_driver_inf(rpi4v3d rpi4v3d.inf)
