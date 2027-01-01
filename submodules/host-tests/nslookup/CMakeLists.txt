# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     nslookup reply host test
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME nslookup.reply SOURCE t_reply.c COMPONENT nslookup OPTIONS -fsanitize=address LIBS -fsanitize=address TIMEOUT 120)
