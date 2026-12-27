# PROJECT:     LiberNT
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the perfdisk counter library
# COPYRIGHT:   Copyright 2026 LiberNT

spec2def(perfdisk.dll perfdisk.spec)

add_library(perfdisk MODULE
    perfdisk.c
    ${CMAKE_CURRENT_BINARY_DIR}/perfdisk.def)

set_module_type(perfdisk win32dll)
target_link_libraries(perfdisk perfprov)
add_importlibs(perfdisk msvcrt kernel32 ntdll)
add_cd_file(TARGET perfdisk DESTINATION reactos/system32 FOR all)
