# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     ATL host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

enable_language(CXX)

host_c_test(NAME atl.list_free_node SOURCE t_list_free_node.cpp INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include TIMEOUT 20)
