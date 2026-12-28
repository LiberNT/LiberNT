# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
# PURPOSE:     Parallel port driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME parport.port_count SOURCE t_port_count.c COMPONENT parport)
host_c_test(NAME parport.write_completion SOURCE t_write_completion.c COMPONENT parport)
