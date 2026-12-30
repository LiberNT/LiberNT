# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Stall end tick arithmetic and CMOS RTC host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT contributors

add_executable(haltime_stall test.c)
target_include_directories(haltime_stall PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${REACTOS_HOST_SOURCE_ROOT}/hal/halx86/apic)
target_compile_options(haltime_stall PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/shim.h -Wall -Wextra)
add_test(NAME haltime.stall COMMAND haltime_stall)

add_executable(haltime_cmos cmos_test.c ${REACTOS_HOST_SOURCE_ROOT}/hal/halx86/generic/cmos.c)
target_include_directories(haltime_cmos BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/cmos)
target_compile_options(haltime_cmos PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME haltime.cmos COMMAND haltime_cmos)

set(HAL_SLEEP ${REACTOS_HOST_SOURCE_ROOT}/hal/halx86/acpi/sleep.c)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/wake_alarm.h SOURCE ${HAL_SLEEP}
    BLOCKS "#define ACPI_FADT_HW_REDUCED" "#define ACPI_GAS_SYSTEM_IO"
        "typedef struct _HALP_ACPI_REGISTER" "} HALP_SLEEP_STATE, *PHALP_SLEEP_STATE;"
        "static BOOLEAN HalpSleepHwReduced;" "static BOOLEAN HalpSleepHwReduced;"
        "static HALP_ACPI_REGISTER HalpPm1aControl;" "static HALP_ACPI_REGISTER HalpSleepStatus;"
    FUNCTIONS HalpSleepReadRegister HalpSleepWriteRegister HalpRtcWakeSupported HalpSetWakeAlarm HalpRtcEvent
        HalpSetWakeEnable HalpArmRtc HalpSleepEnterState)
host_c_test(NAME haltime.wake_alarm SOURCE cmos_test.c COMPONENT ntoskrnl
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/wake_alarm.h INCLUDES ${CMAKE_CURRENT_BINARY_DIR} DEFINES WAKE_ALARM_TEST)
