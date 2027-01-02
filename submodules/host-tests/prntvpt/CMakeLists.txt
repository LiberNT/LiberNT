# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Print ticket host tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME prntvpt.ticket_orientation SOURCE t_ticket_orientation.c COMPONENT prntvpt
    DEFINES _WINSOCK2API_ _WINSOCKAPI_)
