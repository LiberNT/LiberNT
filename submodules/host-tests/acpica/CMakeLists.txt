# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Host regression tests of the ACPICA interpreter the ACPI driver links
# COPYRIGHT:   Copyright 2026 LiberNT

set(ACPICA_DIR ${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/acpi/acpica)
set(ACPI_DRIVER_LISTS ${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/acpi/CMakeLists.txt)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ACPI_DRIVER_LISTS})
file(STRINGS ${ACPI_DRIVER_LISTS} ACPI_DRIVER_LINES REGEX "^[ \t]*acpica/[a-z]+/[a-z0-9]+\\.c\\)?$")
set(ACPICA_HOST_SOURCES "")
foreach(Line IN LISTS ACPI_DRIVER_LINES)
    string(REGEX REPLACE "^[ \t]*(acpica/[a-z]+/[a-z0-9]+\\.c)\\)?$" "\\1" Line "${Line}")
    list(APPEND ACPICA_HOST_SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/acpi/${Line})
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

# These include the driver's source, so they need the interpreter as the driver builds it
foreach(Test gpio_events device_check)
    host_c_test(NAME acpica.${Test} SOURCE t_${Test}.c COMPONENT acpi DEFINES ACPI_USE_SYSTEM_INTTYPES LIBS acpica_driver Threads::Threads)
endforeach()
if(TARGET acpica_gpio_events)
    add_library(acpica_driver STATIC ${ACPICA_HOST_SOURCES} hostosl.c)
    foreach(Property INCLUDE_DIRECTORIES COMPILE_DEFINITIONS COMPILE_OPTIONS)
        get_target_property(Value acpica_gpio_events ${Property})
        set_property(TARGET acpica_driver PROPERTY ${Property} "${Value}")
    endforeach()
    target_compile_options(acpica_driver PRIVATE -w)
endif()

add_executable(acpica_notify_unload t_notify_unload.c)
target_compile_options(acpica_notify_unload PRIVATE -std=gnu11 -g -Wall -Wno-unused-parameter)
target_link_libraries(acpica_notify_unload PRIVATE acpica_hostosl)
add_test(NAME acpica.notify_unload COMMAND acpica_notify_unload)

host_c_test(NAME acpi.pdo_removal SOURCE t_pdo_removal.c COMPONENT acpi DEFINES ACPI_USE_SYSTEM_INTTYPES)
host_c_test(NAME acpi.bus_detach SOURCE t_bus_detach.c COMPONENT acpi DEFINES ACPI_USE_SYSTEM_INTTYPES)
host_c_test(NAME acpi.wake_remove SOURCE t_wake_remove.c COMPONENT acpi DEFINES ACPI_USE_SYSTEM_INTTYPES)
host_c_test(NAME acpica.global_lock_early_sci SOURCE t_global_lock_early_sci.c COMPONENT acpi DEFINES ACPI_USE_SYSTEM_INTTYPES)
