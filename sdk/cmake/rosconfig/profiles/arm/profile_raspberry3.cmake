##
## PROJECT:     LiberNT Build
## LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
## PURPOSE:     Raspberry Pi 3 in 32-bit mode (ARMv7) target profile
## COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
##

set(ROSCONFIG_PROFILE_PACKAGES
    sdbus
    usbdwc2
    smsc95xx
    cyw43455sdio
    cyw43455
    rpiq
    rpilanpropertychange
    bcmgpio
    pi_miniuart
    bcm2836pwm
    rpiwav
    vcos_win32_kern
    vchiq_arm_kern
    vchiq)

if(MESA_GALLIUM_FROM_SOURCE)
    list(APPEND ROSCONFIG_PROFILE_PACKAGES mesa_gallium)
else()
    list(APPEND ROSCONFIG_PROFILE_PACKAGES rpi3vc4_mesa_icd_stage)
endif()
if(REACTOS_USE_WDDM AND (REACTOS_WDDM_TARGET_LEVEL GREATER_EQUAL 2000))
    list(APPEND ROSCONFIG_PROFILE_PACKAGES rpi3vc4)
endif()
set(ROSCONFIG_PROFILE_CONFIGS
    "RPI_SUPPORT:BOOL=ON"
    "RPI3_SUPPORT:BOOL=ON")
