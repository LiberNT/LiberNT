# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     nForce Ethernet driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME nvnet.receive_buffer_space SOURCE t_receive_buffer_space.c COMPONENT nvnet)
