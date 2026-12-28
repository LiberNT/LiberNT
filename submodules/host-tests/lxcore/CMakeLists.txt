# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Linux subsystem device list tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(PciFunctions ${CMAKE_CURRENT_BINARY_DIR}/pci_functions.inc)
host_extract(${PciFunctions} SOURCE ${REACTOS_HOST_SOURCE_ROOT}/subsystems/linux/lxcore/sysdev.c
    FUNCTIONS LxSysDevCollectPciFunctions)
host_c_test(NAME lxcore.pci_functions SOURCE t_pci_functions.c SOURCES ${PciFunctions} INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
