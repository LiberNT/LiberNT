# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Desktop window manager API host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME dwmapi.os_surface_refused SOURCE t_os_surface_refused.c COMPONENT dwmapi)
host_c_test(NAME dwmapi.gdi_blt_via_gdi SOURCE t_gdi_blt_via_gdi.c COMPONENT dwmapi)
