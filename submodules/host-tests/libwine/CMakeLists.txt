# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Wine support library host regression tests
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

host_c_test(NAME libwine.debug_buffers SOURCE t_debug_buffers.c COMPONENT d3dwine LIBS pthread
            OPTIONS -Wno-error=incompatible-pointer-types)
