# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Linux subsystem device list tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(PciFunctions ${CMAKE_CURRENT_BINARY_DIR}/pci_functions.inc)
host_extract(${PciFunctions} SOURCE ${REACTOS_HOST_SOURCE_ROOT}/subsystems/linux/lxcore/sysdev.c
    FUNCTIONS LxSysDevCollectPciFunctions)
host_c_test(NAME lxcore.pci_functions SOURCE t_pci_functions.c SOURCES ${PciFunctions} INCLUDES ${CMAKE_CURRENT_BINARY_DIR})

set(lxcore_dir "${REACTOS_HOST_SOURCE_ROOT}/subsystems/linux/lxcore")
host_extract("${CMAKE_CURRENT_BINARY_DIR}/sync_open.h" SOURCE "${lxcore_dir}/vfs.c"
    FUNCTIONS LxOpenFileFlags? LxNtOpenAs LxNtOpenHandle LxNtCreateById LxNtReopenById LxVfsOpenNode)
host_extract("${CMAKE_CURRENT_BINARY_DIR}/sync_client.h" SOURCE "${lxcore_dir}/drvfs.c"
    FUNCTIONS LxClientCapture LxClientReference LxClientRelease LxCurrentClient LxClientEnter LxClientLeave LxNtCreate LxNtQueryAttributes LxNtReopenFile LxNtCheckExecute LxNtSetName)
host_extract("${CMAKE_CURRENT_BINARY_DIR}/sync_flush.h" SOURCE "${lxcore_dir}/fs.c"
    BLOCKS "LX_SYSCALL(LxSysFsync)" "}")
host_extract("${CMAKE_CURRENT_BINARY_DIR}/sync_error.h" SOURCE "${lxcore_dir}/process.c" FUNCTIONS LxStatusToErrno)
host_c_test(NAME lxcore.sync SOURCE t_sync.c INCLUDES "${CMAKE_CURRENT_BINARY_DIR}" "${lxcore_dir}/amd64"
    SOURCES "${CMAKE_CURRENT_BINARY_DIR}/sync_client.h" "${CMAKE_CURRENT_BINARY_DIR}/sync_open.h" "${CMAKE_CURRENT_BINARY_DIR}/sync_flush.h"
            "${CMAKE_CURRENT_BINARY_DIR}/sync_error.h")
