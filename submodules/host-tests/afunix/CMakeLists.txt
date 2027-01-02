# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Local stream transport tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME afunix.cancel SOURCE t_cancel.c)
host_c_test(NAME afunix.peek SOURCE t_peek.c)
