# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     SPB controller driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME spb.tegrai2c_packet SOURCE t_tegrai2c_packet.c COMPONENT spbcx)
