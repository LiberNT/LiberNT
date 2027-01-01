# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise the IFMON interface command with failed output
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME ifmon.output SOURCE output.c COMPONENT ifmon)
