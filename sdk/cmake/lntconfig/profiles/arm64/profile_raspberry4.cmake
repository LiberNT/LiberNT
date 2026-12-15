# PROJECT:     LiberNT build configuration
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Raspberry Pi 4 target profile
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

set(LNTCONFIG_PROFILE_PACKAGES
    sdbus
    usbdwc2
    bcmgenet
    cyw43455sdio
    cyw43455
    bcmh4bt
    rpiq
    bcm2836pwm
    pi_miniuart
    SerPL011
    bcmspi
    bcmauxspi
    bcmi2c
    bcmgpio
    vcos_win32_kern
    vchiq_arm_kern
    vchiq
    rpi3winsync)

if(MESA_GALLIUM_FROM_SOURCE)
    list(APPEND LNTCONFIG_PROFILE_PACKAGES mesa_gallium)
endif()
if(REACTOS_USE_WDDM AND (REACTOS_WDDM_TARGET_LEVEL GREATER_EQUAL 2000))
    list(APPEND LNTCONFIG_PROFILE_PACKAGES rpi4v3d rpi5vc4um)
endif()
set(LNTCONFIG_PROFILE_CONFIGS
    "BOOTLOADER_SCREEN_LOG_ENTRY:BOOL=ON"
    "RPI_SUPPORT:BOOL=ON"
    "RPI3_SUPPORT:BOOL=OFF"
    "RPI4_SUPPORT:BOOL=ON"
    "RPI5_SUPPORT:BOOL=OFF"
    "NINTENDO_SWITCH_SUPPORT:BOOL=OFF"
    "APPLE_SILICON_SUPPORT:BOOL=OFF")
