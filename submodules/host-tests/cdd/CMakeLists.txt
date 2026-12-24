# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Display driver host regression tests
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

set(CDD_HOST_INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${REACTOS_BINARY_DIR}/sdk/include/dxsdk)
host_c_test(NAME cdd.enable_display SOURCE t_enable_display.c COMPONENT win32k
            INCLUDES ${CDD_HOST_INCLUDES} ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/drivers/displays/cdd)
host_c_test(NAME cdd.framebuf_mapping SOURCE t_framebuf_mapping.c COMPONENT win32k
            INCLUDES ${CDD_HOST_INCLUDES} ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/drivers/displays/framebuf)
host_c_test(NAME cdd.monitor_event SOURCE t_monitor_event.c COMPONENT win32k INCLUDES ${CDD_HOST_INCLUDES})
host_c_test(NAME cdd.redirection_placement SOURCE t_redirection_placement.c COMPONENT win32k
            INCLUDES ${CDD_HOST_INCLUDES} ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/drivers/displays/cdd)
