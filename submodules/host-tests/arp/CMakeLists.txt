# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Verify arp PrintMessageV compiles and runs with a non-pointer struct va_list
# COPYRIGHT:   Copyright 2026 John Fabienke <jfabienke@arqitekta.com>

host_c_test(NAME arp.print_message_valist SOURCE t_print_message_valist.c
    INCLUDES "${LIBERNT_BINARY_DIR}/base/applications/network/arp" "${CMAKE_CURRENT_SOURCE_DIR}/include")
