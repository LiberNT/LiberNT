# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Interactive kernel debugger tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME kd.user_breakpoint SOURCE t_breakpoint.c COMPONENT ntoskrnl ARCH amd64)
