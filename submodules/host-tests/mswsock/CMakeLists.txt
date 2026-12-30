# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Name service provider host tests
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>

host_c_test(NAME mswsock.global_ipv6 SOURCE global_ipv6.c COMPONENT mswsock
    DEFINES _POSIX_C_SOURCE=200809L)
host_c_test(NAME mswsock.local_addresses SOURCE local_addresses.c COMPONENT mswsock
    DEFINES _POSIX_C_SOURCE=200809L)
