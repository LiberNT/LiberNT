# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     HAL ACPI mode switch host regression test
# COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>

add_executable(acpimode_switch test.c ${REACTOS_HOST_SOURCE_ROOT}/hal/halx86/acpi/acpimode.c)
target_compile_options(acpimode_switch PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/shim.h -Wall -Wextra)
target_include_directories(acpimode_switch PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt)
add_test(NAME acpimode.switch COMMAND acpimode_switch)
