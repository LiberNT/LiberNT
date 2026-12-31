# PROJECT:     LiberNT
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the service manager host tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME services.dependents SOURCE t_dependents.c COMPONENT services)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/services_shutdown_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/base/system/services/database.c
    FUNCTIONS ScmLockDatabaseExclusive ScmLockDatabaseShared ScmUnlockDatabase ScmShutdownServiceDatabase)
host_c_test(NAME services.shutdown SOURCE t_shutdown.c COMPONENT services
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/services_shutdown_code.h INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
