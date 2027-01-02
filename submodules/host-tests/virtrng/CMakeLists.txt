# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     VirtIO entropy driver host tests
# COPYRIGHT:   Copyright 2027 LiberNT

host_c_test(NAME virtrng.read_seed SOURCE t_read_seed.c COMPONENT virtrng)
