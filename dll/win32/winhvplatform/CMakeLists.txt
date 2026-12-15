#
# PROJECT:     LiberNT Windows Hypervisor Platform
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build rules of winhvplatform.dll
# COPYRIGHT:   Copyright 2026 LiberNT
#

spec2def(winhvplatform.dll winhvplatform.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    winhvplatform.c
    ${CMAKE_CURRENT_BINARY_DIR}/winhvplatform.def)

add_library(winhvplatform MODULE ${SOURCE} winhvplatform.rc)
set_module_type(winhvplatform win32dll UNICODE)
add_importlibs(winhvplatform msvcrt kernel32 ntdll)
add_cd_file(TARGET winhvplatform DESTINATION reactos/system32 FOR all)
