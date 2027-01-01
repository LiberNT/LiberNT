# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Texts of DirectMusic files
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME dmusic.chunk_string SOURCE t_chunk_string.c COMPONENT dmusic
    OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
