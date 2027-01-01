# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Serial device enumerator host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME serial.legacy_count_width SOURCE t_legacy_count_width.c COMPONENT serenum OPTIONS -fsanitize=address LIBS -fsanitize=address)
