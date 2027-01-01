# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Regional settings panel tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME intl.date_page SOURCE t_date_page.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/cpl/intl
            DEFINES UNICODE _UNICODE WINVER=0xA00 _WIN32_WINNT=0xA00 _WIN32_IE=0x0A00
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
