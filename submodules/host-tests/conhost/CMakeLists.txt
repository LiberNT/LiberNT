# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Console host tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME conhost.win32_input SOURCE t_win32_input.c COMPONENT conhost)
host_c_test(NAME conhost.ambiguous_width SOURCE t_ambiguous_width.c COMPONENT conhost
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/base/system/conhost/width.c)
