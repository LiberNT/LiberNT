# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Filter manager device list tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(VolumeList ${CMAKE_CURRENT_BINARY_DIR}/volume_list.inc)
host_extract(${VolumeList} SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/filters/fltmgr/volume.c
    FUNCTIONS FltpEnumerateFileSystemVolumes)
host_c_test(NAME fltmgr.volume_list SOURCE t_volume_list.c SOURCES ${VolumeList} INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
