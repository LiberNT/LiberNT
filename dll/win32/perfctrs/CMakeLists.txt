# PROJECT:     LiberNT
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the perfctrs counter library
# COPYRIGHT:   Copyright 2026 LiberNT

spec2def(perfctrs.dll perfctrs.spec)

add_library(perfctrs MODULE
    perfctrs.c
    ${CMAKE_CURRENT_BINARY_DIR}/perfctrs.def)

set_module_type(perfctrs win32dll)
target_link_libraries(perfctrs perfprov)
add_importlibs(perfctrs iphlpapi msvcrt kernel32 ntdll)
add_cd_file(TARGET perfctrs DESTINATION reactos/system32 FOR all)
