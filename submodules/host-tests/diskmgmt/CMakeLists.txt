# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Disk Management sidebar theme host tests
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(diskmgmt_sidebar_theme test.c)
target_include_directories(diskmgmt_sidebar_theme PRIVATE ${REACTOS_HOST_SOURCE_ROOT})
target_compile_options(diskmgmt_sidebar_theme PRIVATE -Wall -Wextra -Werror)
add_test(NAME diskmgmt.sidebar_theme COMMAND diskmgmt_sidebar_theme)
