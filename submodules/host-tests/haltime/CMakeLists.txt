# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Stall end tick arithmetic and CMOS RTC host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT contributors

add_executable(haltime_stall test.c)
target_include_directories(haltime_stall PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${LIBERNT_HOST_SOURCE_ROOT}/hal/halx86/apic)
target_compile_options(haltime_stall PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/shim.h -Wall -Wextra)
add_test(NAME haltime.stall COMMAND haltime_stall)

host_c_test(NAME haltime.cmos SOURCE t_cmos.c COMPONENT lib_hal_generic)
host_c_test(NAME haltime.wake_alarm SOURCE t_wake_alarm.c COMPONENT lib_hal_acpi)
