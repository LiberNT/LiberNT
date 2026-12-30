# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Network store interface host-test build configuration
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>

host_c_test(NAME nsi.luid_to_index SOURCE luid_to_index.c COMPONENT nsi
    DEFINES _POSIX_C_SOURCE=200809L
    SOURCES ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/uuid/npi_moduleid.c)
