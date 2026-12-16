# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Shell taskbar host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

find_program(HOST_TEST_CXX NAMES c++ g++ clang++)

add_executable(explorer_tray_icon_alpha t_tray_icon_alpha.c)
target_include_directories(explorer_tray_icon_alpha PRIVATE ${REACTOS_HOST_SOURCE_ROOT})
target_compile_options(explorer_tray_icon_alpha PRIVATE -Wall -Wextra -Werror)
add_test(NAME explorer.tray_icon_alpha COMMAND explorer_tray_icon_alpha)
