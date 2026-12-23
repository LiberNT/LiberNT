# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Windows PowerShell launcher host tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME powershell.cmdline SOURCE t_cmdline.c DEFINES UNICODE _UNICODE)
host_c_test(NAME powershell.settings SOURCE t_settings.c DEFINES UNICODE _UNICODE)
host_c_test(NAME powershell.launcher SOURCE t_launcher.c DEFINES UNICODE _UNICODE INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/conutils)
