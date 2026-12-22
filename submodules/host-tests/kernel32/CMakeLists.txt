# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     KERNEL32 host tests
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

host_c_test(NAME kernel32.copy_same_file SOURCE t_copy_same_file.c COMPONENT kernel32)
