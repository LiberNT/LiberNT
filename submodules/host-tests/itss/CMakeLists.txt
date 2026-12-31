# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Help file reader host tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME itss.help_file SOURCE t_help_file.c COMPONENT itss OPTIONS -fsanitize=address LIBS -fsanitize=address TIMEOUT 60)
