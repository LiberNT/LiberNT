# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     URL retrieval host tests
# COPYRIGHT:   Copyright 2027 LiberNT

host_c_test(NAME cryptnet.retrieve_scheme SOURCE t_retrieve_scheme.c COMPONENT cryptnet
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include
            DEFINES WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
