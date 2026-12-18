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

add_executable(acpica_forward_connection t_forward_connection.c)
target_compile_options(acpica_forward_connection PRIVATE -std=gnu11 -g -Wall -Wno-unused-parameter)
target_link_libraries(acpica_forward_connection PRIVATE acpica_host)
add_test(NAME acpica.forward_connection COMMAND acpica_forward_connection)
