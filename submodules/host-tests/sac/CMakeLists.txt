# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Special Administration Console driver tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME sac.console_input SOURCE t_console_input.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
host_c_test(NAME sac.dispatch SOURCE t_dispatch.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT})
