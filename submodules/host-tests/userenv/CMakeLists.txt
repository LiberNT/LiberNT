# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     User environment library tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME userenv.shared_helpers SOURCE t_shared_helpers.c COMPONENT userenv)
host_c_test(NAME userenv.profile_error SOURCE t_profile_error.c COMPONENT userenv)
