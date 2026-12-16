# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Settings UI host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(systemsettings_refresh_gate test.c)
target_include_directories(systemsettings_refresh_gate PRIVATE ${REACTOS_HOST_SOURCE_ROOT})
target_compile_options(systemsettings_refresh_gate PRIVATE -Wall -Wextra -Werror)
add_test(NAME systemsettings.refresh_gate COMMAND systemsettings_refresh_gate)
