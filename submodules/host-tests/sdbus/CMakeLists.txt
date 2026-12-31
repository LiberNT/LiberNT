# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     SD bus driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME sdbus.power_clock_order SOURCE t_power_clock_order.c COMPONENT sdbus
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT})
host_c_test(NAME sdbus.adma2_tegra SOURCE t_adma2_tegra.c COMPONENT sdbus
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/sd/hardware.c)
host_c_test(NAME sdbus.amd_emmc SOURCE t_amd_emmc.c COMPONENT sdbus)
