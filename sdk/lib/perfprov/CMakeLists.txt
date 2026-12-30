# PROJECT:     LiberNT
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the performance provider library
# COPYRIGHT:   Copyright 2026 LiberNT

add_library(perfprov perfprov.c)
target_include_directories(perfprov PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
add_dependencies(perfprov psdk xdk)
