
list(APPEND HAL_APIC_ASM_SOURCE
    apic/apictrap.S
    apic/tsccal.S)

list(APPEND HAL_APIC_SOURCE
    apic/apic.c
    apic/apictimer.c
    apic/halinit.c
    apic/processor.c
    apic/rtctimer.c
    apic/secondary.c
    apic/tsc.c)

add_asm_files(lib_hal_apic_asm ${HAL_APIC_ASM_SOURCE})
add_library(lib_hal_apic OBJECT ${HAL_APIC_SOURCE} ${lib_hal_apic_asm})
target_compile_definitions(lib_hal_apic PRIVATE CONFIG_SMP)
add_dependencies(lib_hal_apic asm)
