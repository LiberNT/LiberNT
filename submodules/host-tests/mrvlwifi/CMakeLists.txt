# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Marvell Native 802.11 miniport host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

foreach(MRVLWIFI_TEST fwdl cmd port scan assoc key frame pause conn chip irq reorder rx rxdata ps)
    host_c_test(NAME mrvlwifi.${MRVLWIFI_TEST} SOURCE t_${MRVLWIFI_TEST}.c COMPONENT mrvlwifi)
endforeach()
