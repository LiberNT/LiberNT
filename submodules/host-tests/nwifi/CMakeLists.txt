# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Native Wi-Fi filter host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract(${CMAKE_CURRENT_BINARY_DIR}/nwifi_power_defs.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/nwifi/nwifi.h
    BLOCKS "#define NWIFI_CAPABILITY_INFO_APSD" "} NWIFI_POWER_MODE")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/nwifi_power_msm.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/nwifi/msm.h
    BLOCKS "typedef enum _NWIFI_MSM_STATE" "} NWIFI_MSM_STATE;" "#define NWIFI_MAX_BSS_IE" "#define NWIFI_MAX_BSS_CACHE")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/nwifi_power_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/nwifi/power.c
    BLOCKS "static const GUID NwifiPowerSavingModeSetting" "};"
    FUNCTIONS NwifiPowerModeFromValue NwifiBssSupportsApsd NwifiPowerSavingLevel NwifiMsmIsAssociatedLocked
    NwifiMsmCurrentBssSupportsApsdLocked NwifiPowerWorker NwifiPowerQueueUpdate NwifiPowerLevelReset NwifiPowerSettingCallback)
add_executable(nwifi_power t_power.c ${CMAKE_CURRENT_BINARY_DIR}/nwifi_power_defs.h ${CMAKE_CURRENT_BINARY_DIR}/nwifi_power_msm.h
    ${CMAKE_CURRENT_BINARY_DIR}/nwifi_power_code.h)
target_compile_options(nwifi_power PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(nwifi_power PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME nwifi.power COMMAND nwifi_power)
