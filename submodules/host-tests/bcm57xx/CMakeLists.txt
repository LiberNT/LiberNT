# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Broadcom BCM5784M hardware layer host tests
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(bcm57xx_bringup t_bringup.c ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/bcm57xx/hw.c)
target_compile_options(bcm57xx_bringup PRIVATE -std=gnu11 -g -Wall -Wno-format)
target_include_directories(bcm57xx_bringup PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/bcm57xx)
add_test(NAME bcm57xx.bringup COMMAND bcm57xx_bringup)
