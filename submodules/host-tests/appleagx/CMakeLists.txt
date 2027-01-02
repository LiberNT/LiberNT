# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Apple graphics firmware data host regression test
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

host_c_test(NAME appleagx.fw SOURCE test.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include)
