# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Service control client host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(SC_QUERY ${REACTOS_HOST_SOURCE_ROOT}/base/applications/sc/query.c)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/sc_query_code.h SOURCE ${SC_QUERY} FUNCTIONS EnumServices)
host_c_test(NAME sc.query SOURCE t_query.c SOURCES ${CMAKE_CURRENT_BINARY_DIR}/sc_query_code.h
            INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
