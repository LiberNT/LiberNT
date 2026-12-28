# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     TDI helper library host-test build configuration
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>

host_c_test(NAME tdilib.entity_list SOURCE entity_list.c COMPONENT tdilib
    DEFINES _POSIX_C_SOURCE=200809L)
