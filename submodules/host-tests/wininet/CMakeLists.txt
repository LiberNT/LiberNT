# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Internet client library host tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME wininet.recent_year SOURCE t_recent_year.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/wininet ${LIBERNT_BINARY_DIR}/dll/win32/wininet
    DEFINES __LIBERNT__ _GNU_SOURCE
    OPTIONS -fsanitize=address LIBS -fsanitize=address)
