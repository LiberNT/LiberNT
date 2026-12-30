# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Socket provider host-test build configuration
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME msafd.async_select SOURCE async-select.c COMPONENT msafd)
host_c_test(NAME msafd.connect_error SOURCE connect-error.c COMPONENT msafd)
host_c_test(NAME msafd.select SOURCE select.c COMPONENT msafd
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
host_c_test(NAME afd.packet_disconnect_status SOURCE packets-shutdown.c COMPONENT msafd)
