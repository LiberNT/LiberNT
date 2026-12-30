# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Serial controller tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME serial.uart SOURCE t_uart.c)
host_c_test(NAME serial.queue SOURCE t_queue.c SOURCES ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/drivers/csq/csq.c)
host_c_test(NAME serial.device SOURCE t_device.c SOURCES ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/drivers/csq/csq.c)
