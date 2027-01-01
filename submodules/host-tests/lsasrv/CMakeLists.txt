# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Local security authority host-test build configuration
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME lsasrv.logon_context SOURCE t_logon_context.c COMPONENT lsasrv)
host_c_test(NAME lsasrv.private_data SOURCE t_private_data.c COMPONENT lsasrv)
