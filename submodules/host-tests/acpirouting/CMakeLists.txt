# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     ACPI PCI interrupt routing host regression test
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

set(BUS_DIR ${LIBERNT_HOST_SOURCE_ROOT}/ntos/bus)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/routing.h SOURCE ${BUS_DIR}/acpi.c
    FUNCTIONS LbpValue LbpLittle LbpDescriptor LbpInterrupt LbpLink LbpBusRoutes LbpRoute)
add_executable(acpi_pci_routing t_routes.c ${CMAKE_CURRENT_BINARY_DIR}/routing.h ${BUS_DIR}/aml.c)
target_include_directories(acpi_pci_routing PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${HOSTWDK_DIR}/include ${BUS_DIR})
target_compile_options(acpi_pci_routing PRIVATE -Wall -Wextra)
add_test(NAME acpi.pci_routing COMMAND acpi_pci_routing)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/hal_config.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/hal/pciconfig.h
    FUNCTIONS PciHalReadConfig PciHalWriteConfig)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_region.h SOURCE ${BUS_DIR}/eval.c
    BLOCKS "typedef struct _BUS_NUMBERING" "static BUS_NUMBERING *LbpNumbering;"
    FUNCTIONS LbpFunctionObject LbpFunctionNumber LbpPciRootId LbpFunctionMissing LbpRegionPci)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_config_types.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/xdk/iotypes.h
    BLOCKS "typedef struct _PCI_SLOT_NUMBER" "} PCI_COMMON_HEADER, *PPCI_COMMON_HEADER;"
           "#define PCI_EXTENDED_CONFIG_LENGTH" "#define PCI_CARDBUS_BRIDGE_TYPE")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_ids.h SOURCE ${BUS_DIR}/pciids.c
    BLOCKS "#define PCI_CAPABILITY_WALK_LIMIT" "#define PCI_CAPABILITY_WALK_LIMIT"
    FUNCTIONS PciIdsReadConfig PciIdsBridgeSubsystem)
add_executable(acpi_pci_config t_pci_config.c ${BUS_DIR}/aml.c ${CMAKE_CURRENT_BINARY_DIR}/hal_config.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_config_types.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_region.h ${CMAKE_CURRENT_BINARY_DIR}/pci_ids.h)
target_include_directories(acpi_pci_config PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${HOSTWDK_DIR}/include ${BUS_DIR})
target_compile_options(acpi_pci_config PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME acpi.pci_config COMMAND acpi_pci_config)

add_executable(acpi_aml t_aml.c
    ${CMAKE_CURRENT_BINARY_DIR}/pci_config_types.h ${CMAKE_CURRENT_BINARY_DIR}/pci_region.h)
target_include_directories(acpi_aml PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${BUS_DIR})
target_compile_options(acpi_aml PRIVATE -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(acpi_aml PRIVATE -fsanitize=address,undefined)
add_test(NAME acpi.aml COMMAND acpi_aml)

add_executable(acpi_ec t_ec.c)
target_include_directories(acpi_ec PRIVATE ${BUS_DIR})
target_compile_options(acpi_ec PRIVATE -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(acpi_ec PRIVATE -fsanitize=address,undefined)
add_test(NAME acpi.embedded_controller COMMAND acpi_ec)

set(UACPI_TESTS "" CACHE PATH "Trusted external uACPI tests directory, enables acpi_uacpi")
set(UACPI_INCLUDE "" CACHE PATH "Include directory of the same uACPI checkout")
if(UACPI_TESTS AND UACPI_INCLUDE)
    find_package(Threads REQUIRED)
    set(UACPI_RUNNER)
    foreach(name test_runner helpers interface_impl api_tests aml_threads event_tests)
        list(APPEND UACPI_RUNNER ${UACPI_TESTS}/runner/${name}.c)
    endforeach()
    set_source_files_properties(${UACPI_RUNNER} PROPERTIES COMPILE_OPTIONS -w)
    add_executable(acpi_uacpi t_uacpi.c ${UACPI_RUNNER})
    target_include_directories(acpi_uacpi PRIVATE ${BUS_DIR} ${UACPI_INCLUDE})
    target_compile_definitions(acpi_uacpi PRIVATE _GNU_SOURCE UACPI_KERNEL_INITIALIZATION)
    target_compile_options(acpi_uacpi PRIVATE -Wall -Wextra -fsanitize=address,undefined -fno-sanitize=function -fno-sanitize-recover=all)
    target_link_options(acpi_uacpi PRIVATE -fsanitize=address,undefined)
    target_link_libraries(acpi_uacpi PRIVATE Threads::Threads)
    foreach(name fixed-events global-lock bad-checksum-tables)
        add_test(NAME acpi.uacpi_${name} COMMAND acpi_uacpi --builtin ${name})
    endforeach()
endif()

host_extract(${CMAKE_CURRENT_BINARY_DIR}/aml_heap.h SOURCE ${BUS_DIR}/bus.h
    BLOCKS "typedef struct _BUS_HEAP" "} BUS_HEAP;")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/aml_sync.h SOURCE ${BUS_DIR}/acpi.c
    BLOCKS "typedef struct _BUS_BLOCK" "} BUS_BLOCK;" "typedef enum" "static ULONG LbpSerialCalls"
        "typedef struct _BUS_CALLOUT" "} BUS_CALLOUT;"
    FUNCTIONS LbpSuspendAml LbpResumeAml LbpAllocate LbpRewind LbpTemporary LbpFreeHeap LbpFinishWait LbpCancelWait LbpStopAml LbpStopGpioWaits LbpWakeAml LbpWaitAml
        LbpStackAvailable LbpRunCallout LbpRunBlock)
add_executable(acpi_sync t_sync.c ${BUS_DIR}/aml.c
    ${CMAKE_CURRENT_BINARY_DIR}/aml_heap.h ${CMAKE_CURRENT_BINARY_DIR}/aml_sync.h)
target_include_directories(acpi_sync PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${HOSTWDK_DIR}/include
    ${BUS_DIR} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include)
target_compile_options(acpi_sync PRIVATE -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(acpi_sync PRIVATE -fsanitize=address,undefined)
add_test(NAME acpi.blocking_wait COMMAND acpi_sync)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/bus_dma.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/bus/bus.c
    FUNCTIONS LbpDma)
add_executable(acpi_bus_dma t_dma.c ${CMAKE_CURRENT_BINARY_DIR}/bus_dma.h)
target_include_directories(acpi_bus_dma PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME acpi.bus_dma COMMAND acpi_bus_dma)

add_executable(run_aslts run_aslts.c)
add_executable(run_uacpi run_uacpi.c)
target_compile_options(run_aslts PRIVATE -Wall -Wextra)
target_compile_options(run_uacpi PRIVATE -Wall -Wextra)

# Standalone host builds have no PE images to inspect.
if(LIBERNT_BINARY_DIR AND EXISTS "${LIBERNT_BINARY_DIR}/build.ninja")
    add_executable(acpi_bus_shims t_shims.c)
    target_compile_options(acpi_bus_shims PRIVATE -Wall -Wextra)
    add_test(NAME acpi.bus_shims COMMAND acpi_bus_shims ${LIBERNT_BINARY_DIR})
    set_tests_properties(acpi.bus_shims PROPERTIES REQUIRED_FILES
        "${LIBERNT_BINARY_DIR}/ntos/ntoskrnl.exe;${LIBERNT_BINARY_DIR}/drivers/bus/pci/pci.sys;${LIBERNT_BINARY_DIR}/drivers/bus/acpi/acpi.sys")
endif()

host_extract(${CMAKE_CURRENT_BINARY_DIR}/bus_relations.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/bus/bus.c
    FUNCTIONS LbpRelationChild LbpCollectRelations LbpRelations)
add_executable(acpi_bus_relations t_relations.c ${CMAKE_CURRENT_BINARY_DIR}/bus_relations.h)
target_include_directories(acpi_bus_relations PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME acpi.bus_relations COMMAND acpi_bus_relations)

set(ACPI_KMTEST ${LIBERNT_HOST_SOURCE_ROOT}/modules/rostests/kmtests/ntos_io)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/eval.h SOURCE ${BUS_DIR}/eval.c
    FUNCTIONS LbpArgument LbpOutput LbpDecodeArgs LbpEvaluate)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/conversions.h SOURCE ${ACPI_KMTEST}/IoAcpiIoctl.c
    FUNCTIONS TestConversions)
add_executable(acpi_eval t_eval.c ${BUS_DIR}/aml.c ${CMAKE_CURRENT_BINARY_DIR}/eval.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_config_types.h ${CMAKE_CURRENT_BINARY_DIR}/pci_region.h
    ${CMAKE_CURRENT_BINARY_DIR}/conversions.h)
target_include_directories(acpi_eval PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${HOSTWDK_DIR}/include
    ${BUS_DIR} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include)
target_compile_options(acpi_eval PRIVATE -Wall -Wextra -Wno-multichar -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(acpi_eval PRIVATE -fsanitize=address,undefined)
add_test(NAME acpi.eval_gpio_events COMMAND acpi_eval events)
add_test(NAME acpi.eval_buffers COMMAND acpi_eval buffers)
add_test(NAME acpi.eval_arguments COMMAND acpi_eval arguments)
add_test(NAME acpi.eval_packages COMMAND acpi_eval packages)
add_test(NAME acpi.eval_shared_buffer COMMAND acpi_eval shared)
add_test(NAME acpi.eval_retained_values COMMAND acpi_eval retained)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/rh_types.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/drivers/reshubio.h
    BLOCKS "#define IOCTL_RH_REGISTER_CONNECTION" "} RH_REGISTER_CONNECTION_INPUT, *PRH_REGISTER_CONNECTION_INPUT;")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/rh_io.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/reshub/reshub.c
    BLOCKS "#define RH_AML_LARGE_HEADER_LENGTH" "} RH_FILE_CONTEXT, *PRH_FILE_CONTEXT;"
           "static LIST_ENTRY RhConnectionList" "static ULONGLONG RhNextAllocatedConnectionId"
    FUNCTIONS RhFindConnectionLocked RhParseConnectionId RhDestroyConnection RhReleaseConnection RhCreateClose RhRegisterConnection RhQueryConnection RhFreeConnection
        RhReadUshort RhReadUlong RhParseI2cConnection RhWriteUshort RhWriteUlong RhConnectionMatchesType RhSerialBusTypeMatches
        RhApplyConnectionParameters RhInputConnectionId RhCopyPatchedEntry RhAllocateUpdateConnection)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/serial_io.h SOURCE ${BUS_DIR}/serial.c
    FUNCTIONS LbpTransferSerial)
add_executable(acpi_serial_io t_serial_io.c ${CMAKE_CURRENT_BINARY_DIR}/rh_types.h
    ${CMAKE_CURRENT_BINARY_DIR}/rh_io.h ${CMAKE_CURRENT_BINARY_DIR}/serial_io.h)
target_include_directories(acpi_serial_io PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${HOSTWDK_DIR}/include
    ${BUS_DIR} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include)
target_compile_options(acpi_serial_io PRIVATE -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(acpi_serial_io PRIVATE -fsanitize=address,undefined)
add_test(NAME acpi.serial_io COMMAND acpi_serial_io)

find_program(ACPI_IASL iasl)
if(ACPI_IASL)
    set(SSDT ${CMAKE_CURRENT_BINARY_DIR}/IoAcpiConversions)
    add_custom_command(OUTPUT ${SSDT}.aml
        COMMAND ${ACPI_IASL} -oa -p ${SSDT} ${ACPI_KMTEST}/IoAcpiConversions.asl
        DEPENDS ${ACPI_KMTEST}/IoAcpiConversions.asl VERBATIM)
    target_sources(acpi_eval PRIVATE ${SSDT}.aml)
    add_test(NAME acpi.eval_conversions COMMAND acpi_eval conversions ${SSDT}.aml)
    foreach(name IoAcpiTables IoAcpiOem IoAcpiNvs IoAcpiFields IoAcpiPartial IoAcpiPci)
        add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${name}.aml
            COMMAND ${ACPI_IASL} -oa -p ${CMAKE_CURRENT_BINARY_DIR}/${name} ${ACPI_KMTEST}/${name}.asl
            DEPENDS ${ACPI_KMTEST}/${name}.asl VERBATIM)
        target_sources(acpi_eval PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/${name}.aml)
    endforeach()
    add_test(NAME acpi.dynamic_tables COMMAND acpi_eval tables IoAcpiTables.aml IoAcpiOem.aml IoAcpiNvs.aml)
    add_test(NAME acpi.eval_fields COMMAND acpi_eval fields IoAcpiFields.aml)
    add_test(NAME acpi.eval_partial COMMAND acpi_eval partial IoAcpiPartial.aml)
    add_test(NAME acpi.eval_pci COMMAND acpi_eval pci IoAcpiPci.aml)
    set(SERIAL_ASL ${CMAKE_CURRENT_SOURCE_DIR}/serial_bus.asl)
    set(SERIAL_AML ${CMAKE_CURRENT_BINARY_DIR}/serial_bus)
    add_custom_command(OUTPUT ${SERIAL_AML}.aml
        COMMAND ${ACPI_IASL} -oa -p ${SERIAL_AML} ${SERIAL_ASL}
        DEPENDS ${SERIAL_ASL} VERBATIM)
    add_executable(acpi_serial t_serial.c ${BUS_DIR}/aml.c ${SERIAL_AML}.aml)
    target_include_directories(acpi_serial PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${HOSTWDK_DIR}/include
        ${BUS_DIR} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include)
    target_compile_options(acpi_serial PRIVATE -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all)
    target_link_options(acpi_serial PRIVATE -fsanitize=address,undefined)
    add_test(NAME acpi.serial_bus COMMAND acpi_serial serial_bus.aml)
    set(EVENTS_AML ${CMAKE_CURRENT_BINARY_DIR}/events)
    add_custom_command(OUTPUT ${EVENTS_AML}.aml
        COMMAND ${ACPI_IASL} -oa -p ${EVENTS_AML} ${CMAKE_CURRENT_SOURCE_DIR}/events.asl
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/events.asl VERBATIM)
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/controller_query.h SOURCE ${BUS_DIR}/acpievent.c
        BLOCKS "typedef struct _BUS_CONTROLLER" "} BUS_CONTROLLER;"
        FUNCTIONS LbpQueryController LbpServiceController)
    add_executable(acpi_event t_event.c ${BUS_DIR}/aml.c ${EVENTS_AML}.aml ${CMAKE_CURRENT_BINARY_DIR}/controller_query.h)
    target_include_directories(acpi_event PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${HOSTWDK_DIR}/include ${BUS_DIR} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include)
    target_compile_options(acpi_event PRIVATE -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all)
    target_link_options(acpi_event PRIVATE -fsanitize=address,undefined)
    add_test(NAME acpi.events COMMAND acpi_event events.aml)
else()
    message(STATUS "iasl unavailable, acpi.eval_conversions needs the IoAcpiConversions SSDT")
endif()

host_extract(${CMAKE_CURRENT_BINARY_DIR}/bindings.h SOURCE ${BUS_DIR}/eval.c
    FUNCTIONS LbpBindFunction LbpUnbindFunction)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/removal.h SOURCE ${BUS_DIR}/bus.c
    FUNCTIONS LbpDisableInterface LbpCleanup LbpDeleteChild LbpComplete LbpPowerDown LbpDeleteChildren LbpRemove LbpSetChildPower LbpPowerWorker LbpDispatch)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/sleep_dispatch.h SOURCE ${BUS_DIR}/sleep.c
    FUNCTIONS LbpSetSystemState)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/requests.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/xdk/iotypes.h
    BLOCKS "#define IRP_MJ_DEVICE_CONTROL" "#define IRP_MN_SURPRISE_REMOVAL"
           "#define IRP_MN_WAIT_WAKE" "#define IRP_MN_QUERY_POWER")
add_executable(acpi_pdo_removal t_removal.c ${CMAKE_CURRENT_BINARY_DIR}/requests.h
    ${CMAKE_CURRENT_BINARY_DIR}/bindings.h ${CMAKE_CURRENT_BINARY_DIR}/removal.h ${CMAKE_CURRENT_BINARY_DIR}/sleep_dispatch.h)
target_include_directories(acpi_pdo_removal PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${HOSTWDK_DIR}/include
    ${BUS_DIR} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include)
target_compile_options(acpi_pdo_removal PRIVATE -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(acpi_pdo_removal PRIVATE -fsanitize=address,undefined)
add_test(NAME acpi.pdo_removal COMMAND acpi_pdo_removal remove)
add_test(NAME acpi.bus_removal COMMAND acpi_pdo_removal bus)
add_test(NAME acpi.pdo_power COMMAND acpi_pdo_removal power)
add_test(NAME acpi.pdo_power_dispatch COMMAND acpi_pdo_removal dispatch)
add_test(NAME acpi.pdo_button COMMAND acpi_pdo_removal button)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/power_set.h SOURCE ${BUS_DIR}/bus.h
    BLOCKS "typedef struct _BUS_POWER_SET" "} BUS_POWER_SET, *PBUS_POWER_SET;")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/gpio_binding.h SOURCE ${BUS_DIR}/acpi.c
    FUNCTIONS LbpRequestCheck LbpNotify LbpRegionRegistration LbpUpdateSerial LbpRefreshSerial LbpSerialAccess
              LbpGpioConnect LbpGpioDisconnect LbpDetachNode LbpGpioAccess
              LbpLittle LbpDescriptor LbpGpioMethod LbpParseGpioEvents LbpQueryGpioEvents LbpDispatchGpioEvent
              LbpValue LbpInteger LbpDependenciesReady LbpPresent LbpSwitchResource LbpDropPower LbpPowerList LbpLosesPower LbpTakePower LbpChangePower)
add_executable(acpi_connections t_connections.c ${BUS_DIR}/aml.c
    ${CMAKE_CURRENT_BINARY_DIR}/gpio_binding.h ${CMAKE_CURRENT_BINARY_DIR}/power_set.h)
target_include_directories(acpi_connections PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include ${BUS_DIR} ${HOSTWDK_DIR}/include)
target_compile_options(acpi_connections PRIVATE -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(acpi_connections PRIVATE -fsanitize=address,undefined)
add_test(NAME acpi.forward_connection COMMAND acpi_connections gpio)
add_test(NAME acpi.gpio_events COMMAND acpi_connections events)
add_test(NAME acpi.device_check COMMAND acpi_connections check)
add_test(NAME acpi.power_resource_gpio COMMAND acpi_connections power)
add_test(NAME acpi.gpio_registration COMMAND acpi_connections registration)
if(ACPI_IASL)
    add_dependencies(acpi_connections acpi_serial)
    add_test(NAME acpi.serial_registration COMMAND acpi_connections serial serial_bus.aml)
endif()

host_extract(${CMAKE_CURRENT_BINARY_DIR}/region_registration.h SOURCE ${BUS_DIR}/acpi.c FUNCTIONS LbpRegionRegistration)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/regions.h SOURCE ${BUS_DIR}/eval.c
    BLOCKS "typedef struct _BUS_REGION_HANDLER" "static BUS_REGION_HANDLER *LbpHandlers;"
    FUNCTIONS LbpUnlinkHandler LntAcpiRegisterOpRegionHandler LntAcpiDeRegisterOpRegionHandler
              LbpAccessRegister LbpAccessPort LbpAccessRegion)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/opcodes.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/ddk/oprghdlr.h
    BLOCKS "#define ACPI_OPREGION_ACCESS_AS_RAW" "#define ACPI_OPREGION_ACCESS_AT_HIGH_LEVEL"
           "#define ACPI_OPREGION_REGION_SPACE_CMOS_CONFIG" "#define ACPI_OPREGION_REGION_SPACE_CMOS_CONFIG")
add_executable(acpi_regions t_regions.c ${BUS_DIR}/aml.c
    ${CMAKE_CURRENT_BINARY_DIR}/region_registration.h
    ${CMAKE_CURRENT_BINARY_DIR}/regions.h ${CMAKE_CURRENT_BINARY_DIR}/opcodes.h)
target_include_directories(acpi_regions PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${HOSTWDK_DIR}/include
    ${BUS_DIR} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include)
target_compile_options(acpi_regions PRIVATE -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(acpi_regions PRIVATE -fsanitize=address,undefined)
add_test(NAME acpi.cmos_region COMMAND acpi_regions)

host_c_test(NAME acpi.dispatch_tables SOURCE t_dispatch_tables.c COMPONENT ntoskrnl)
host_c_test(NAME acpi.tpm2_power SOURCE t_register_pages.c DEFINES TEST_TPM2_POWER)
host_c_test(NAME acpi.register_pages SOURCE t_register_pages.c COMPONENT ntoskrnl)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/memio.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/resourcelength.c
    BLOCKS "typedef struct _RTLP_LENGTH_FORM" "} RTLP_LENGTH_FORM;" FROM "static const RTLP_LENGTH_FORM RtlpLengthForms")
host_c_test(NAME acpi.pci_debugger SOURCE t_pci_debugger.c COMPONENT ntoskrnl
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/memio.h INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
host_c_test(NAME acpi.pci_messages SOURCE t_pci_messages.c COMPONENT ntoskrnl)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_remove_power.h SOURCE ${BUS_DIR}/bus.c FUNCTIONS LbpPowerDown)
host_c_test(NAME acpi.pci_start SOURCE t_pci_start.c COMPONENT ntoskrnl
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/pci_remove_power.h INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
host_c_test(NAME acpi.pci_functions SOURCE t_pci_functions.c COMPONENT ntoskrnl)
host_c_test(NAME acpi.intelpmc_power SOURCE t_sleep.c DEFINES TEST_INTELPMC_POWER ARCH amd64)
host_c_test(NAME acpi.pci_linkpower SOURCE t_pci_linkpower.c COMPONENT ntoskrnl)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/bus_query.h SOURCE ${BUS_DIR}/bus.c FUNCTIONS LbpResources LbpQueryResources)
host_c_test(NAME acpi.bus_resources SOURCE t_resources.c COMPONENT ntoskrnl
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/memio.h ${CMAKE_CURRENT_BINARY_DIR}/bus_query.h INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
host_extract(${CMAKE_CURRENT_BINARY_DIR}/firmres.h SOURCE ${BUS_DIR}/acpi.c
    FUNCTIONS LbpLittle LbpDescriptor LbpInterrupt)
host_c_test(NAME acpi.firmware_resources SOURCE t_firmres.c COMPONENT ntoskrnl
    SOURCES ${BUS_DIR}/firmres.c ${BUS_DIR}/choices.c ${CMAKE_CURRENT_BINARY_DIR}/memio.h ${CMAKE_CURRENT_BINARY_DIR}/bus_query.h ${CMAKE_CURRENT_BINARY_DIR}/firmres.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
host_extract(${CMAKE_CURRENT_BINARY_DIR}/start_device.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/io/pnpmgr/pnpquery.c FUNCTIONS PiIrpStartDevice)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/report_resources.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/io/iomgr/iorsrc.c
    FUNCTIONS PnpDetermineResourceListSize IopIsResourceListValid IopDetectResourceConflict IoReportResourceUsage IoReportResourceForDetection)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/start_child.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/io/pnpmgr/pnpstate.c FUNCTIONS PiRebalanceParent PiProcessStartDevice)
host_c_test(NAME pnp.bridge_windows SOURCE t_bridge_windows.c COMPONENT ntoskrnl
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/start_child.h ${CMAKE_CURRENT_BINARY_DIR}/start_device.h ${CMAKE_CURRENT_BINARY_DIR}/report_resources.h ${CMAKE_CURRENT_BINARY_DIR}/memio.h INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
host_extract(${CMAKE_CURRENT_BINARY_DIR}/empty_slot.h SOURCE ${BUS_DIR}/slot.c FUNCTIONS LbpEmptySlot)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/rescan_bus.h SOURCE ${BUS_DIR}/bus.c FUNCTIONS LbpRelationChild LbpInsertCompanion LbpCollectRelations LbpRelations LbpResources LbpQueryResources)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pci_payload.h SOURCE ${BUS_DIR}/pcicap.c FUNCTIONS LbpFindCapability LbpLimitPayload LbpMatchPayload)
host_c_test(NAME acpi.pci_rescan SOURCE t_pci_rescan.c COMPONENT ntoskrnl
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/memio.h ${CMAKE_CURRENT_BINARY_DIR}/empty_slot.h ${CMAKE_CURRENT_BINARY_DIR}/rescan_bus.h
        ${CMAKE_CURRENT_BINARY_DIR}/pci_payload.h INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
host_extract(${CMAKE_CURRENT_BINARY_DIR}/acpi_start.h SOURCE ${BUS_DIR}/bus.c FUNCTIONS LbpStart)
host_c_test(NAME acpi.intelocwdt_power SOURCE t_power_wait.c DEFINES TEST_INTELOCWDT_POWER)
host_c_test(NAME acpi.device_start SOURCE t_acpi_start.c COMPONENT ntoskrnl SOURCES ${CMAKE_CURRENT_BINARY_DIR}/acpi_start.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR})

if(ACPI_IASL)
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/aml_module.h SOURCE ${BUS_DIR}/acpi.c
        BLOCKS "typedef struct _BUS_BLOCK" "} BUS_BLOCK;" "typedef enum" "static ULONG LbpSerialCalls"
            "typedef struct _BUS_CALLOUT" "} BUS_CALLOUT;"
        FUNCTIONS LbpAcquireAml LbpAmlOwned LbpReleaseAml LbpSuspendAml LbpResumeAml LbpFinishWait LbpCancelWait LbpStopAml LbpWakeAml LbpWaitAml
            LbpAllocate LbpRewind LbpTemporary LbpFreeHeap LbpStackAvailable LbpRunCallout LbpRunBlock LbpTimer LbpStall LbpOpenContext
            LbpValue LbpAwaitPower LbpSwitchResource LbpDropPower LbpPowerList LbpLosesPower LbpTakePower LbpHoldPower LbpChangePower LbpSetPower LbpReleasePower LbpForgetPower)
    set(POWER_AML ${CMAKE_CURRENT_BINARY_DIR}/power_wait)
    add_custom_command(OUTPUT ${POWER_AML}.aml
        COMMAND ${ACPI_IASL} -oa -p ${POWER_AML} ${CMAKE_CURRENT_SOURCE_DIR}/power_wait.asl
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/power_wait.asl VERBATIM)
    host_c_test(NAME acpi.power_wait SOURCE t_power_wait.c COMPONENT ntoskrnl TIMEOUT 30 LIBS pthread
        SOURCES ${BUS_DIR}/aml.c ${CMAKE_CURRENT_BINARY_DIR}/aml_module.h ${POWER_AML}.aml
        INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR} DEFINES "TEST_AML=\"${POWER_AML}.aml\"")

    set(HAL_SLEEP ${LIBERNT_HOST_SOURCE_ROOT}/hal/halx86/acpi/sleep.c)
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/hal_sleep_types.h SOURCE ${HAL_SLEEP}
        BLOCKS "#define ACPI_FADT_HW_REDUCED" "#define ACPI_GAS_SYSTEM_IO"
            "typedef struct _HALP_ACPI_REGISTER" "} HALP_SLEEP_STATE, *PHALP_SLEEP_STATE;"
            "static HALP_SLEEP_STATE HalpSleepStates" "static HALP_SLEEP_STATE HalpPowerOffState;"
            "static PFACS HalpSleepFacs;" "static HALP_ACPI_REGISTER HalpSleepStatus;")
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/hal_sleep_code.h SOURCE ${HAL_SLEEP}
        FUNCTIONS HalpSleepMapRegister HalpSleepReadRegister HalpSleepWriteRegister HalpSleepMapFacs HalpSleepMapRegisters
            HalpRtcWakeSupported HalpSetWakeAlarm HalpRtcEvent HalpSetWakeEnable HalpArmRtc
            HalpSleepEnterState HalpAcpiPowerOffHandler HalpRegisterPowerOff HalpSleepRegisterState HalpInitPowerManagement)
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/sleep_power.h SOURCE ${BUS_DIR}/acpi.c FUNCTIONS LbpNextNode LbpInteger LbpRestorePower LbpLittle LbpDescriptor LbpInterrupt LbpLink LbpRoute)
    set(SLEEP_AML ${CMAKE_CURRENT_BINARY_DIR}/sleep)
    add_custom_command(OUTPUT ${SLEEP_AML}.aml
        COMMAND ${ACPI_IASL} -oa -p ${SLEEP_AML} ${CMAKE_CURRENT_SOURCE_DIR}/sleep.asl
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/sleep.asl VERBATIM)
    host_c_test(NAME acpi.sleep SOURCE t_sleep.c COMPONENT ntoskrnl TIMEOUT 30 LIBS pthread
        SOURCES ${CMAKE_CURRENT_BINARY_DIR}/memio.h ${BUS_DIR}/aml.c ${CMAKE_CURRENT_BINARY_DIR}/aml_module.h ${CMAKE_CURRENT_BINARY_DIR}/hal_sleep_types.h
            ${CMAKE_CURRENT_BINARY_DIR}/hal_sleep_code.h ${CMAKE_CURRENT_BINARY_DIR}/sleep_power.h ${CMAKE_CURRENT_BINARY_DIR}/acpi_start.h ${SLEEP_AML}.aml
        INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR} DEFINES "TEST_AML=\"${SLEEP_AML}.aml\"")

    host_extract(${CMAKE_CURRENT_BINARY_DIR}/wake_integer.h SOURCE ${BUS_DIR}/acpi.c FUNCTIONS LbpInteger)
    set(WAKE_AML ${CMAKE_CURRENT_BINARY_DIR}/wake)
    add_custom_command(OUTPUT ${WAKE_AML}.aml
        COMMAND ${ACPI_IASL} -oa -p ${WAKE_AML} ${CMAKE_CURRENT_SOURCE_DIR}/wake.asl
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/wake.asl VERBATIM)
    host_c_test(NAME acpi.wake SOURCE t_wake.c COMPONENT ntoskrnl TIMEOUT 30 LIBS pthread
        SOURCES ${BUS_DIR}/aml.c ${CMAKE_CURRENT_BINARY_DIR}/aml_module.h ${CMAKE_CURRENT_BINARY_DIR}/wake_integer.h ${WAKE_AML}.aml
        INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR} DEFINES "TEST_AML=\"${WAKE_AML}.aml\"")
    host_c_test(NAME acpi.pme SOURCE t_pme.c COMPONENT ntoskrnl TIMEOUT 30 LIBS pthread
        SOURCES ${CMAKE_CURRENT_BINARY_DIR}/acpi_start.h ${BUS_DIR}/aml.c ${CMAKE_CURRENT_BINARY_DIR}/aml_module.h ${CMAKE_CURRENT_BINARY_DIR}/wake_integer.h ${WAKE_AML}.aml
        INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR} DEFINES "TEST_AML=\"${WAKE_AML}.aml\"")

    add_test(NAME acpi.hotplug COMMAND acpi_pme hotplug)

    host_extract(${CMAKE_CURRENT_BINARY_DIR}/slot_integer.h SOURCE ${BUS_DIR}/acpi.c FUNCTIONS LbpInteger)
    set(SLOT_AML ${CMAKE_CURRENT_BINARY_DIR}/slot)
    add_custom_command(OUTPUT ${SLOT_AML}.aml
        COMMAND ${ACPI_IASL} -oa -p ${SLOT_AML} ${CMAKE_CURRENT_SOURCE_DIR}/slot.asl
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/slot.asl VERBATIM)
    host_c_test(NAME acpi.slot SOURCE t_slot.c COMPONENT ntoskrnl TIMEOUT 30 LIBS pthread
        SOURCES ${BUS_DIR}/aml.c ${CMAKE_CURRENT_BINARY_DIR}/aml_module.h ${CMAKE_CURRENT_BINARY_DIR}/slot_integer.h ${SLOT_AML}.aml
        INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR} DEFINES "TEST_AML=\"${SLOT_AML}.aml\"")

    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/controller_module.h "#include \"controller_registration.h\"\n#include \"controller_add.h\"\n")
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/controller_registration.h SOURCE ${BUS_DIR}/acpi.c
        FUNCTIONS LbpStopGpioWaits LbpRegionRegistration LbpRequestCheck LbpGpioConnect LbpGpioDisconnect LbpDetachNode)
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/controller_add.h SOURCE ${BUS_DIR}/acpievent.c
        BLOCKS "typedef struct _BUS_CONTROLLER" "} BUS_CONTROLLER;" "static BUS_CONTROLLER *LbpControllers" "static BUS_CONTROLLER *LbpControllers"
        FUNCTIONS LbpFreeController LbpAddController)
    set(CONTROLLER_AML ${CMAKE_CURRENT_BINARY_DIR}/controller_ready)
    add_custom_command(OUTPUT ${CONTROLLER_AML}.aml
        COMMAND ${ACPI_IASL} -oa -p ${CONTROLLER_AML} ${CMAKE_CURRENT_SOURCE_DIR}/controller_ready.asl
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/controller_ready.asl VERBATIM)
    host_c_test(NAME acpi.controller_ready SOURCE t_controller_ready.c COMPONENT ntoskrnl TIMEOUT 30 LIBS pthread
        SOURCES ${BUS_DIR}/aml.c ${CMAKE_CURRENT_BINARY_DIR}/aml_module.h ${CMAKE_CURRENT_BINARY_DIR}/controller_registration.h
            ${CMAKE_CURRENT_BINARY_DIR}/controller_add.h ${CONTROLLER_AML}.aml
        INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR} DEFINES "TEST_AML=\"${CONTROLLER_AML}.aml\"")

    host_extract(${CMAKE_CURRENT_BINARY_DIR}/event_locks.h SOURCE ${BUS_DIR}/acpievent.c
        BLOCKS "typedef struct _BUS_WORK" "} BUS_CONTROLLER;" "static AML_EVENTS *LbpEvents;" "static BUS_WORK *LbpFixedWork"
        FUNCTIONS LbpLockEvents LbpUnlockEvents LbpRunWork LbpEventWorker LbpNotifyWorker LbpEventDeferred LbpQueueWork
            LbpNotificationsPending LbpFirmwareLock LbpLockController LbpUnlockController LbpFindController LbpRegionLock LbpAccessController)
    host_c_test(NAME acpi.event_locks SOURCE t_event_locks.c COMPONENT ntoskrnl TIMEOUT 30 LIBS pthread
        SOURCES ${BUS_DIR}/aml.c ${BUS_DIR}/ec.c ${CMAKE_CURRENT_BINARY_DIR}/aml_module.h ${CMAKE_CURRENT_BINARY_DIR}/event_locks.h ${CONTROLLER_AML}.aml
        INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR} ${BUS_DIR} DEFINES "TEST_AML=\"${CONTROLLER_AML}.aml\"")

    host_extract(${CMAKE_CURRENT_BINARY_DIR}/thermal_enum.h SOURCE ${BUS_DIR}/acpi.c
        FUNCTIONS LbpStopGpioWaits LbpRegionRegistration LbpRequestCheck LbpDetachNode LbpInteger LbpPciRoot LbpDependenciesReady LbpPresent LbpFindRoot LbpFirmwareDevice
            LbpNextNode LbpRestorePower)
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/thermal_notify.h SOURCE ${BUS_DIR}/acpievent.c FUNCTIONS LbpDeliverNotify)
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/thermal_module.h "#include \"thermal_enum.h\"\n#include \"thermal_notify.h\"\n")
    set(THERMAL_AML ${CMAKE_CURRENT_BINARY_DIR}/thermal)
    add_custom_command(OUTPUT ${THERMAL_AML}.aml
        COMMAND ${ACPI_IASL} -oa -p ${THERMAL_AML} ${CMAKE_CURRENT_SOURCE_DIR}/thermal.asl
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/thermal.asl VERBATIM)
    host_c_test(NAME acpi.thermal SOURCE t_thermal.c COMPONENT ntoskrnl TIMEOUT 30 LIBS pthread
        SOURCES ${BUS_DIR}/aml.c ${BUS_DIR}/osc.c ${CMAKE_CURRENT_BINARY_DIR}/aml_module.h ${CMAKE_CURRENT_BINARY_DIR}/thermal_enum.h
            ${CMAKE_CURRENT_BINARY_DIR}/thermal_notify.h ${THERMAL_AML}.aml
        INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR} DEFINES "TEST_AML=\"${THERMAL_AML}.aml\"")

    host_extract(${CMAKE_CURRENT_BINARY_DIR}/faulty_devices.h SOURCE ${BUS_DIR}/acpi.c
        FUNCTIONS LbpInteger LbpLittle LbpDescriptor LbpInterrupt LbpLink LbpBusRoutes LbpPciRoot LbpDependenciesReady LbpPresent LbpFindRoot
            LbpFirmwareDevice LbpScanAcpi)
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/faulty_resources.h SOURCE ${BUS_DIR}/bus.c FUNCTIONS LbpResources)
    set(FAULTY_AML ${CMAKE_CURRENT_BINARY_DIR}/faulty_devices)
    add_custom_command(OUTPUT ${FAULTY_AML}.aml
        COMMAND ${ACPI_IASL} -oa -f -p ${FAULTY_AML} ${CMAKE_CURRENT_SOURCE_DIR}/faulty_devices.asl
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/faulty_devices.asl VERBATIM)
    host_c_test(NAME acpi.faulty_devices SOURCE t_faulty_devices.c COMPONENT ntoskrnl TIMEOUT 30 LIBS pthread
        SOURCES ${CMAKE_CURRENT_BINARY_DIR}/memio.h ${BUS_DIR}/aml.c ${BUS_DIR}/osc.c ${BUS_DIR}/firmres.c ${BUS_DIR}/choices.c ${CMAKE_CURRENT_BINARY_DIR}/aml_module.h ${CMAKE_CURRENT_BINARY_DIR}/faulty_devices.h
            ${CMAKE_CURRENT_BINARY_DIR}/faulty_resources.h ${FAULTY_AML}.aml
        INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR} DEFINES "TEST_AML=\"${FAULTY_AML}.aml\"")

    host_extract(${CMAKE_CURRENT_BINARY_DIR}/companion_acpi.h SOURCE ${BUS_DIR}/acpi.c
        FUNCTIONS LbpFirmwareRoot LbpRequestCheck LbpNotify LbpFindFunction LbpDetachNode LbpInvalidateRoots LbpResetWakes LbpRefreshAcpi)
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/companion_eval.h SOURCE ${BUS_DIR}/eval.c
        FUNCTIONS LbpController LbpScopeFunction LbpBindFunction LbpUnbindFunction)
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/companion_pci.h SOURCE ${BUS_DIR}/pci.c
        FUNCTIONS LbpConfig LbpAddFunction LbpFindChild LbpReadFunctionId LbpScanSlots LbpScanPci
            LbpAnswers LbpStillThere LbpRefreshPci LbpAnnounceSlot)
    set(COMPANION_AML ${CMAKE_CURRENT_BINARY_DIR}/companion)
    add_custom_command(OUTPUT ${COMPANION_AML}.aml
        COMMAND ${ACPI_IASL} -oa -p ${COMPANION_AML} ${CMAKE_CURRENT_SOURCE_DIR}/companion.asl
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/companion.asl VERBATIM)
    host_c_test(NAME acpi.pci_companion SOURCE t_companion.c COMPONENT ntoskrnl TIMEOUT 30 LIBS pthread
        SOURCES ${CMAKE_CURRENT_BINARY_DIR}/memio.h ${BUS_DIR}/aml.c ${BUS_DIR}/osc.c ${BUS_DIR}/firmres.c ${BUS_DIR}/choices.c
            ${CMAKE_CURRENT_BINARY_DIR}/aml_module.h ${CMAKE_CURRENT_BINARY_DIR}/faulty_devices.h ${CMAKE_CURRENT_BINARY_DIR}/companion_acpi.h
            ${CMAKE_CURRENT_BINARY_DIR}/companion_eval.h ${CMAKE_CURRENT_BINARY_DIR}/companion_pci.h ${COMPANION_AML}.aml
        INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR} DEFINES "TEST_AML=\"${COMPANION_AML}.aml\"")

    host_extract(${CMAKE_CURRENT_BINARY_DIR}/table_unload.h SOURCE ${BUS_DIR}/acpi.c
        FUNCTIONS LbpAllocateTable LbpFreeTable LbpCanUnload LbpDetachNode LbpRequestCheck)
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/table_unload_controller.h SOURCE ${BUS_DIR}/eval.c FUNCTIONS LbpController)
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/table_unload_events.h SOURCE ${BUS_DIR}/acpievent.c FUNCTIONS LbpTablesChanged)
    set(UNLOAD_AML ${CMAKE_CURRENT_BINARY_DIR}/table_unload)
    add_custom_command(OUTPUT ${UNLOAD_AML}0.aml ${UNLOAD_AML}1.aml
        COMMAND ${ACPI_IASL} -oa -f -p ${UNLOAD_AML}0 ${CMAKE_CURRENT_SOURCE_DIR}/table_unload.asl
        COMMAND ${ACPI_IASL} -oa -f -D LOADED -p ${UNLOAD_AML}1 ${CMAKE_CURRENT_SOURCE_DIR}/table_unload.asl
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/table_unload.asl VERBATIM)
    host_c_test(NAME acpi.table_unload SOURCE t_table_unload.c COMPONENT ntoskrnl TIMEOUT 30 LIBS pthread
        SOURCES ${CMAKE_CURRENT_BINARY_DIR}/memio.h ${BUS_DIR}/aml.c ${BUS_DIR}/osc.c ${BUS_DIR}/firmres.c ${BUS_DIR}/choices.c ${CMAKE_CURRENT_BINARY_DIR}/aml_module.h ${CMAKE_CURRENT_BINARY_DIR}/faulty_devices.h
            ${CMAKE_CURRENT_BINARY_DIR}/faulty_resources.h ${CMAKE_CURRENT_BINARY_DIR}/table_unload.h ${CMAKE_CURRENT_BINARY_DIR}/table_unload_controller.h
            ${CMAKE_CURRENT_BINARY_DIR}/table_unload_events.h ${UNLOAD_AML}0.aml ${UNLOAD_AML}1.aml
        INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR} ${BUS_DIR}
        DEFINES "TEST_AML=\"${UNLOAD_AML}0.aml\"" "LOADED_AML=\"${UNLOAD_AML}1.aml\"")
endif()

host_extract(${CMAKE_CURRENT_BINARY_DIR}/bridge_bus.h SOURCE ${BUS_DIR}/eval.c FUNCTIONS LbpBridgeBus)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/bridge_acpi.h SOURCE ${BUS_DIR}/acpi.c
    FUNCTIONS LbpValue LbpLittle LbpDescriptor LbpInterrupt LbpRoute LbpLink LbpBusRoutes LbpInterruptModel LbpInteger LbpNextNode LbpMarkLinks
        LbpDisableLinks LbpReadRoutes)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/bridge_pci.h SOURCE ${BUS_DIR}/pci.c FUNCTIONS LbpPciRoute)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/bridge_routing.h "#include \"bridge_acpi.h\"\n#include \"bridge_pci.h\"\n")
add_executable(acpi_bridge_routes t_bridge_routes.c ${BUS_DIR}/aml.c ${CMAKE_CURRENT_BINARY_DIR}/pci_config_types.h
    ${CMAKE_CURRENT_BINARY_DIR}/pci_region.h ${CMAKE_CURRENT_BINARY_DIR}/bridge_bus.h
    ${CMAKE_CURRENT_BINARY_DIR}/bridge_acpi.h ${CMAKE_CURRENT_BINARY_DIR}/bridge_pci.h)
target_include_directories(acpi_bridge_routes PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${HOSTWDK_DIR}/include
    ${BUS_DIR} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include)
target_compile_options(acpi_bridge_routes PRIVATE -Wall -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(acpi_bridge_routes PRIVATE -fsanitize=address,undefined)
add_test(NAME acpi.bridge_routes COMMAND acpi_bridge_routes)

add_executable(pnp_device_text t_devtext.c)
target_include_directories(pnp_device_text PRIVATE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include)
target_compile_options(pnp_device_text PRIVATE -Wall -Wextra -fshort-wchar -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(pnp_device_text PRIVATE -fsanitize=address,undefined)
add_test(NAME pnp.device_text COMMAND pnp_device_text)
