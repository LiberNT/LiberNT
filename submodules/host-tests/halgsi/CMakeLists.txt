# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     HAL interrupt line shape host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME halgsi.device_shape SOURCE t_device_shape.c COMPONENT lib_hal_generic)

set(LA64_HAL ${REACTOS_HOST_SOURCE_ROOT}/hal/halloongarch64)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/la64_regs.h SOURCE ${LA64_HAL}/halp.h
    BLOCKS "#define HALP_LA64_PCH_PIC_ID " "#define HALP_LA64_LIOINTC_VECTOR_BASE"
           "#define HALP_LA64_PLATFORM_NONE" "} HALP_LA64_PLATFORM,")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/la64_pins.h SOURCE ${LA64_HAL}/intc.c
    BLOCKS "typedef struct _HALP_LA64_PIN_SHAPE" "static HALP_LA64_PIN_SHAPE HalpLa64Pins"
    FUNCTIONS HalpLa64IsPchPin HalpLa64WiredVector HalpSetAcpiInterruptShape HalpLa64UnmaskPin)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/la64_uart.h SOURCE ${LA64_HAL}/uart.c
    FUNCTIONS HalpLa64GetUartResource)
host_c_test(NAME halgsi.loongarch_pins SOURCE t_loongarch_pins.c
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/la64_uart.h ${CMAKE_CURRENT_BINARY_DIR}/la64_regs.h ${CMAKE_CURRENT_BINARY_DIR}/la64_pins.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
