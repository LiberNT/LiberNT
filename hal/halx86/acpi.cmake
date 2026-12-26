
include_directories(include ${REACTOS_SOURCE_DIR}/drivers/bus/acpi/acpica/include)

list(APPEND HAL_ACPI_SOURCE
    ${REACTOS_SOURCE_DIR}/hal/arch/common/acpi/halacpi.c
    ${REACTOS_SOURCE_DIR}/hal/arch/common/acpi/halpnpdd.c
    ${REACTOS_SOURCE_DIR}/hal/arch/common/acpi/tables.c
    ${REACTOS_SOURCE_DIR}/hal/arch/common/acpi/acpival.c
    ${REACTOS_SOURCE_DIR}/hal/arch/common/acpi/acpifault.c
    acpi/halacpi.c
    acpi/halpnpdd.c
    acpi/busemul.c
    acpi/madt.c
    legacy/bus/pcibus.c
    legacy/bus/pciroot.c)

if(ARCH STREQUAL "amd64")
    list(APPEND HAL_ACPI_SOURCE
        apic/msivec.c
        acpi/pcidiscovery.c
        acpi/sleep.c
        smp/amd64/lowstub.c)
    list(APPEND HAL_ACPI_ASM_SOURCE
        smp/amd64/apentry.S)
elseif(ARCH STREQUAL "i386")
    list(APPEND HAL_ACPI_SOURCE
        acpi/sleep.c
        smp/i386/lowstub.c)
    list(APPEND HAL_ACPI_ASM_SOURCE
        smp/i386/wakestub.S)
endif()

# Needed to compile while using ACPICA
if(ARCH STREQUAL "amd64")
    add_definitions(-DWIN64)
endif()

add_asm_files(lib_hal_acpi_asm ${HAL_ACPI_ASM_SOURCE})
add_library(lib_hal_acpi OBJECT ${HAL_ACPI_SOURCE} ${lib_hal_acpi_asm})
target_compile_definitions(lib_hal_acpi PRIVATE CONFIG_SMP)
# pcidiscovery.c names devices from the shared PCI tables
target_include_directories(lib_hal_acpi PRIVATE $<TARGET_PROPERTY:halcommon,INTERFACE_INCLUDE_DIRECTORIES>)
add_dependencies(lib_hal_acpi halcommon asm)
add_pch(lib_hal_acpi include/hal.h ${HAL_ACPI_SOURCE})
add_dependencies(lib_hal_acpi bugcodes xdk)
