# PROJECT:     LiberNT
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the perfproc counter library
# COPYRIGHT:   Copyright 2026 LiberNT

spec2def(perfproc.dll perfproc.spec)

add_library(perfproc MODULE
    perfproc.c
    ${CMAKE_CURRENT_BINARY_DIR}/perfproc.def)

set_module_type(perfproc win32dll)
target_link_libraries(perfproc perfprov)
add_importlibs(perfproc msvcrt kernel32 ntdll)
add_cd_file(TARGET perfproc DESTINATION reactos/system32 FOR all)
