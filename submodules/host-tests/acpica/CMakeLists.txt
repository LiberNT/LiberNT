# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Host regression tests of the ACPICA interpreter the ACPI driver links
# COPYRIGHT:   Copyright 2026 LiberNT

set(ACPICA_DIR ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/acpi/acpica)
set(ACPI_DRIVER_LISTS ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/acpi/CMakeLists.txt)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ACPI_DRIVER_LISTS})
file(STRINGS ${ACPI_DRIVER_LISTS} ACPI_DRIVER_LINES REGEX "^[ \t]*acpica/[a-z]+/[a-z0-9]+\\.c\\)?$")
set(ACPICA_HOST_SOURCES "")
foreach(Line IN LISTS ACPI_DRIVER_LINES)
    string(REGEX REPLACE "^[ \t]*(acpica/[a-z]+/[a-z0-9]+\\.c)\\)?$" "\\1" Line "${Line}")
    list(APPEND ACPICA_HOST_SOURCES ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/acpi/${Line})
endforeach()
add_library(acpica_host STATIC ${ACPICA_HOST_SOURCES})
target_include_directories(acpica_host PUBLIC ${ACPICA_DIR}/include)
target_compile_definitions(acpica_host PUBLIC ACPI_USE_LOCAL_CACHE ASSERT=assert)
target_compile_options(acpica_host PRIVATE -include assert.h -UNDEBUG)
target_compile_options(acpica_host PRIVATE -std=gnu11 -w)

add_library(acpica_hostosl STATIC hostosl.c)
target_compile_options(acpica_hostosl PRIVATE -std=gnu11 -g -Wall -Wno-unused-parameter)
find_package(Threads REQUIRED)
target_link_libraries(acpica_hostosl PUBLIC acpica_host Threads::Threads)

add_executable(acpica_forward_connection t_forward_connection.c)
target_compile_options(acpica_forward_connection PRIVATE -std=gnu11 -g -Wall -Wno-unused-parameter)
target_link_libraries(acpica_forward_connection PRIVATE acpica_hostosl)
add_test(NAME acpica.forward_connection COMMAND acpica_forward_connection)

add_executable(acpica_class_code t_class_code.c)
target_compile_options(acpica_class_code PRIVATE -std=gnu11 -g -Wall -Wno-unused-parameter)
target_link_libraries(acpica_class_code PRIVATE acpica_hostosl)
add_test(NAME acpica.class_code COMMAND acpica_class_code)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/gpio_events_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/acpi/gpioevent.c
    FROM "#define ACPI_GPIO_EVENT_TAG")
add_executable(acpica_gpio_events t_gpio_events.c ${CMAKE_CURRENT_BINARY_DIR}/gpio_events_code.h)
target_compile_options(acpica_gpio_events PRIVATE -std=gnu11 -g -Wall -Wno-unused-parameter -Wno-unused-function)
target_include_directories(acpica_gpio_events PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(acpica_gpio_events PRIVATE acpica_hostosl)
add_test(NAME acpica.gpio_events COMMAND acpica_gpio_events)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/device_check_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/acpi/devcheck.c
    FROM "static const ACPI_NAMESPACE_NODE AcpiDepartedNode;")
add_executable(acpica_device_check t_device_check.c ${CMAKE_CURRENT_BINARY_DIR}/device_check_code.h)
target_compile_options(acpica_device_check PRIVATE -std=gnu11 -g -Wall -Wno-unused-parameter -Wno-unused-function)
target_include_directories(acpica_device_check PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(acpica_device_check PRIVATE acpica_hostosl)
add_test(NAME acpica.device_check COMMAND acpica_device_check)

add_executable(acpica_notify_unload t_notify_unload.c)
target_compile_options(acpica_notify_unload PRIVATE -std=gnu11 -g -Wall -Wno-unused-parameter)
target_link_libraries(acpica_notify_unload PRIVATE acpica_hostosl)
add_test(NAME acpica.notify_unload COMMAND acpica_notify_unload)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/pdo_removal_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/acpi/pnp.c
    FUNCTIONS Bus_InvalidateUnreportedRelations Bus_UpdateReportedPdos Bus_DestroyUnlinkedPdos? Bus_QueryChildRelations Bus_UnlinkMissingPdo Bus_DestroyPdo
              Bus_InitializePdo)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pdo_snapshot_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/acpi/acpienum.c
    FUNCTIONS Bus_SnapshotPdoHandles)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/bus_detach_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/acpi/busmgr/bus.c
    FUNCTIONS acpi_bus_check_device? acpi_bus_check_scope? acpi_bus_notify acpi_bus_detach)
add_executable(acpi_pdo_removal t_pdo_removal.c ${CMAKE_CURRENT_BINARY_DIR}/pdo_removal_code.h
    ${CMAKE_CURRENT_BINARY_DIR}/pdo_snapshot_code.h ${CMAKE_CURRENT_BINARY_DIR}/bus_detach_code.h)
target_compile_options(acpi_pdo_removal PRIVATE -std=gnu11 -g -Wall -Wno-unused-parameter -Wno-unused-function -Wno-multichar)
target_include_directories(acpi_pdo_removal PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME acpi.pdo_removal COMMAND acpi_pdo_removal)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/wake_remove_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/acpi/wake.c
    BLOCKS "typedef struct _ACPI_WAKE_CONTEXT" "} ACPI_WAKE_CONTEXT" "static KSPIN_LOCK AcpiWakeLock;" "static SYSTEM_POWER_STATE"
    FUNCTIONS AcpiWakeAllowedLocked AcpiWakeQueueWorkLocked AcpiWakeWorker AcpiWakeTakeIrpLocked AcpiWakeCancel
              AcpiWakeCompleteDevice? AcpiWakeComplete AcpiWakeRemoveDevice)
add_executable(acpi_wake_remove t_wake_remove.c ${CMAKE_CURRENT_BINARY_DIR}/wake_remove_code.h)
target_compile_options(acpi_wake_remove PRIVATE -std=gnu11 -g -Wall -Wno-unused-parameter -Wno-unused-function -Wno-multichar)
target_include_directories(acpi_wake_remove PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME acpi.wake_remove COMMAND acpi_wake_remove)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/global_lock_code.h SOURCE ${ACPICA_DIR}/events/evglock.c
    FUNCTIONS AcpiEvInitGlobalLockHandler AcpiEvRemoveGlobalLockHandler)
add_executable(acpica_global_lock_early_sci t_global_lock_early_sci.c ${CMAKE_CURRENT_BINARY_DIR}/global_lock_code.h)
target_compile_options(acpica_global_lock_early_sci PRIVATE -std=gnu11 -g -Wall -Werror -Wno-unused-function)
target_include_directories(acpica_global_lock_early_sci PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME acpica.global_lock_early_sci COMMAND acpica_global_lock_early_sci)
