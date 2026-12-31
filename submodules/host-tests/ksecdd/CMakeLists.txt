# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Kernel security driver host tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME ksecdd.arm_machine_counter SOURCE t_arm_machine_counter.c COMPONENT ksecdd ARCH arm64)
