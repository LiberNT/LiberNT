# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Battery class driver tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME battery.class SOURCE t_battc.c SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/drivers/csq/csq.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/battery/battc DEFINES _BATTERYCLASS_)
