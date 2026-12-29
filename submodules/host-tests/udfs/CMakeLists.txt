# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
# PURPOSE:     UDF driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract(${CMAKE_CURRENT_BINARY_DIR}/udfs_descriptors.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/udfs/volume.c
    BLOCKS "typedef struct _UDFS_DESCRIPTORS" "} UDFS_DESCRIPTORS")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/udfs_verify_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/udfs/volume.c
    FUNCTIONS UdfsVerifyVolume)
host_c_test(NAME udfs.verify_flag SOURCE t_verify_flag.c COMPONENT udfs
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/udfs_descriptors.h ${CMAKE_CURRENT_BINARY_DIR}/udfs_verify_code.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
