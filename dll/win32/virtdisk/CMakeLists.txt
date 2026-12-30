#
# PROJECT:     LiberNT Virtual Disk API
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Build rules of virtdisk.dll
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
#

spec2def(virtdisk.dll virtdisk.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    virtdisk.c
    ${CMAKE_CURRENT_BINARY_DIR}/virtdisk.def)

add_library(virtdisk MODULE ${SOURCE} virtdisk.rc)
set_module_type(virtdisk win32dll UNICODE)
add_importlibs(virtdisk msvcrt kernel32 ntdll)
add_cd_file(TARGET virtdisk DESTINATION reactos/system32 FOR all)
