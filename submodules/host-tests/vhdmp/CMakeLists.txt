# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Virtual hard disk driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract(${CMAKE_CURRENT_BINARY_DIR}/vhdmp_flush_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/storage/vhdmp/vhdmp.c
    FUNCTIONS VhdmpCompleteIrp VhdmpQueueSrb VhdmpWorker VhdmpDispatch)
host_c_test(NAME vhdmp.flush_ordering SOURCE t_flush_ordering.c COMPONENT vhdmp
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/vhdmp_flush_code.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
host_c_test(NAME vhdmp.port_count SOURCE t_port_count.c COMPONENT vhdmp)
