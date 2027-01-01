# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise the NetShell argument parser without registering a helper
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME netsh.tags SOURCE tags.c COMPONENT netsh)
