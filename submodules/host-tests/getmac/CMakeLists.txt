# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     getmac host-test build configuration
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME getmac.remote_address SOURCE remote-address.c
    DEFINES UNICODE _UNICODE
    OPTIONS -fsanitize=address
    LIBS -fsanitize=address)
