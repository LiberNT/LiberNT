# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     I/O manager host-test build configuration
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>

host_c_test(NAME iomgr.irp_lookaside SOURCE t_irp_lookaside.c COMPONENT ntoskrnl)
host_c_test(NAME iomgr.csq SOURCE t_csq.c COMPONENT ntoskrnl)
host_c_test(NAME iomgr.vpb_release SOURCE t_vpb_release.c COMPONENT ntoskrnl)
