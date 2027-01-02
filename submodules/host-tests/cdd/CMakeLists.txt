# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Display driver host regression tests
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

set(CDD_HOST_INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${LIBERNT_BINARY_DIR}/sdk/include/dxsdk)
host_c_test(NAME cdd.screen SOURCE t_screen.c COMPONENT cdd INCLUDES ${CDD_HOST_INCLUDES})
host_c_test(NAME cdd.surface SOURCE t_surface.c COMPONENT cdd INCLUDES ${CDD_HOST_INCLUDES})
host_c_test(NAME cdd.turned_pointer SOURCE t_turned_pointer.c COMPONENT cdd INCLUDES ${CDD_HOST_INCLUDES})
