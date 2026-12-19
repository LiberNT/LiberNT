# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     SD bus driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract(${CMAKE_CURRENT_BINARY_DIR}/sdbus_power_clock_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/sd/fdo.c
    FUNCTIONS SdBusPowerUpBus)
add_executable(sdbus_power_clock_order t_power_clock_order.c ${CMAKE_CURRENT_BINARY_DIR}/sdbus_power_clock_code.h)
target_compile_options(sdbus_power_clock_order PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(sdbus_power_clock_order PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/sdk/include)
add_test(NAME sdbus.power_clock_order COMMAND sdbus_power_clock_order)
