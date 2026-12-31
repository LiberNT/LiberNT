# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Virtual hard disk driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME vhdmp.flush_ordering SOURCE t_flush_ordering.c COMPONENT vhdmp)
host_c_test(NAME vhdmp.port_count SOURCE t_port_count.c COMPONENT vhdmp)
