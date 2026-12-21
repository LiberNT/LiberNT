# The LoongArch64 HAL. The export catalog is the shared hal.spec, exactly as
# every other architecture uses it; the -arch=loongarch64 entries it carries
# are the private kernel/HAL bridge.
spec2def(hal.dll ../hal.spec ADD_IMPORTLIB)

add_library(hal MODULE
    cache.c
    clock.c
    firmware.c
    ../arch/common/acpi/acpival.c
    dma.c
    haldispatch.c
    halinit.c
    halpnpdd.c
    intc.c
    pci.c
    platform.c
    profile.c
    rtc.c
    ../arch/common/acpi/acpifault.c
    ../arch/common/generic/secondary.c
    smp.c
    apentry.S
    stubs.c
    timer.c
    uart.c
    ${CMAKE_CURRENT_BINARY_DIR}/hal.def)
set_module_type(hal kerneldll ENTRYPOINT 0)
target_link_libraries(hal halcommon libcntpr)
add_importlibs(hal ntoskrnl)
target_compile_definitions(hal PRIVATE _NTHAL_ _NTHALDLL_)
target_include_directories(hal PRIVATE ${REACTOS_SOURCE_DIR}/ntos/include ${REACTOS_SOURCE_DIR}/hal/arch/common/include)
add_dependencies(hal xdk psdk bugcodes)
add_cd_file(TARGET hal DESTINATION reactos/system32 NO_CAB FOR all)
