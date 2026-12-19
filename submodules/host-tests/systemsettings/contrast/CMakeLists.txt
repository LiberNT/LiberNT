# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     System Settings contrast theme visual style restore tests
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(systemsettings_contrast_style_test t_contrast_style.c)
target_include_directories(systemsettings_contrast_style_test PRIVATE
    "${REACTOS_HOST_SOURCE_ROOT}/base/applications/systemsettings")
target_compile_options(systemsettings_contrast_style_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME systemsettings.contrast_style COMMAND systemsettings_contrast_style_test)
