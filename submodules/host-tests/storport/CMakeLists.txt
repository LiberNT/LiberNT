# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Storage port driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME storport.srb_extension_pool SOURCE t_srb_extension_pool.c COMPONENT storport)
if(TARGET storport_srb_extension_pool)
    target_compile_options(storport_srb_extension_pool PRIVATE -fsanitize=address -fno-omit-frame-pointer)
    target_link_options(storport_srb_extension_pool PRIVATE -fsanitize=address)
endif()
