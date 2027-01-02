# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     TCP/IP Winsock helper host-test build configuration
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>

host_c_test(NAME wshtcpip.address_list_sort SOURCE address_list_sort.c COMPONENT wshtcpip
    DEFINES _POSIX_C_SOURCE=200809L)
host_c_test(NAME wshtcpip.bind_entity SOURCE bind_entity.c COMPONENT wshtcpip
    DEFINES _POSIX_C_SOURCE=200809L)
host_c_test(NAME wshtcpip.interface_list SOURCE interface_list.c COMPONENT wshtcpip
    DEFINES _POSIX_C_SOURCE=200809L OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
host_c_test(NAME wshtcpip.socket_options SOURCE socket_options.c COMPONENT wshtcpip
    DEFINES _POSIX_C_SOURCE=200809L OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
host_c_test(NAME wshtcpip.control_codes SOURCE control_codes.c COMPONENT wshtcpip
    DEFINES _POSIX_C_SOURCE=200809L OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
host_c_test(NAME wshtcpip.helper_calls SOURCE helper_calls.c COMPONENT wshtcpip
    DEFINES _POSIX_C_SOURCE=200809L OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
