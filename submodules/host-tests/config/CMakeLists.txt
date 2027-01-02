# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the registry key fixtures
# COPYRIGHT:   Copyright 2026 LiberNT

set(CMLIB ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/cmlib)
file(GLOB CMLIB_SOURCES CONFIGURE_DEPENDS ${CMLIB}/*.c)
set(sanitize -fsanitize=address -fno-omit-frame-pointer)

host_c_test(NAME config.app_hive_close SOURCE t_app_hive_close.c COMPONENT ntoskrnl)
host_c_test(NAME config.hive_flush_hard_errors SOURCE t_hive_flush_hard_errors.c COMPONENT ntoskrnl)
host_c_test(NAME config.recovered_hive_write SOURCE t_recovered_hive_write.c COMPONENT ntoskrnl)
host_c_test(NAME config.two_key_locks SOURCE t_two_key_locks.c COMPONENT ntoskrnl)
host_c_test(NAME config.security_cache_lock SOURCE t_security_cache_lock.c COMPONENT ntoskrnl)
host_c_test(NAME config.rename_key SOURCE t_rename_key.c COMPONENT ntoskrnl INCLUDES ${CMLIB}
    OPTIONS ${sanitize} LIBS -fsanitize=address SOURCES ${CMLIB_SOURCES})
host_c_test(NAME config.value_cells SOURCE t_value_cells.c COMPONENT ntoskrnl INCLUDES ${CMLIB}
    OPTIONS ${sanitize} LIBS -fsanitize=address SOURCES ${CMLIB_SOURCES} TIMEOUT 120)
host_c_test(NAME config.key_name SOURCE t_key_name.c COMPONENT ntoskrnl
    OPTIONS ${sanitize} LIBS -fsanitize=address
    CASES 100 32766 32768 65530 65532 65534 65536 65538 66000 131072 200000)

file(GLOB CONFIG_COPY_CMLIB CONFIGURE_DEPENDS ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/cmlib/*.c)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/copy_key_walk.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/config/cmkeycache.c
    FUNCTIONS CmpIsDescendantKcb CmpGetDeepestDescendantLevel)
host_c_test(NAME config.copy_key SOURCE t_copy_key.c COMPONENT ntoskrnl
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/cmlib
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/copy_key_walk.h ${LIBERNT_HOST_SOURCE_ROOT}/ntos/config/cmmerge.c ${LIBERNT_HOST_SOURCE_ROOT}/ntos/config/cmkeysecurity.c
            ${LIBERNT_HOST_SOURCE_ROOT}/ntos/config/cmsecurecache.c ${LIBERNT_HOST_SOURCE_ROOT}/ntos/config/cmbackend.c
            ${LIBERNT_HOST_SOURCE_ROOT}/ntos/config/cmbigdata.c ${LIBERNT_HOST_SOURCE_ROOT}/ntos/config/cmkeyapi.c ${CONFIG_COPY_CMLIB})
