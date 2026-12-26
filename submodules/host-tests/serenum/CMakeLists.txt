# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Serial device enumerator host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME serenum.pdo_queries SOURCE t_pdo_queries.c
    SOURCES ${REACTOS_HOST_SOURCE_ROOT}/drivers/serial/serenum/pdo.c)

find_program(SERENUM_PYTHON NAMES python3 python REQUIRED)
add_test(NAME serenum.port_filter
    COMMAND "${SERENUM_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/port_filter.py"
            "${REACTOS_HOST_SOURCE_ROOT}/media/inf/msports.inf")
