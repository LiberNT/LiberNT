# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Stall end tick arithmetic and CMOS RTC host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT contributors

host_c_test(NAME haltime.stall SOURCE test.c COMPONENT lib_hal_generic)
host_c_test(NAME haltime.cmos SOURCE t_cmos.c COMPONENT lib_hal_generic)
host_c_test(NAME haltime.wake_alarm SOURCE t_wake_alarm.c COMPONENT lib_hal_acpi)
