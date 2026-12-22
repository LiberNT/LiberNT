# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     SCSI port driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME scsiport.dos_port_name SOURCE t_dos_port_name.c COMPONENT scsiport)
host_c_test(NAME scsiport.adapter_scan_keys SOURCE t_adapter_scan_keys.c COMPONENT scsiport)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/storport_msi.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/storage/port/storport/storport.c
    BLOCKS "        case ExtFunctionAcquireMSISpinLock:" "        case ExtFunctionGetPfns:")
add_executable(storport_dump_msi t_dump_msi.c ${CMAKE_CURRENT_BINARY_DIR}/storport_msi.h)
target_include_directories(storport_dump_msi PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME storport.dump_msi COMMAND storport_dump_msi)
