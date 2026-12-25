# PROJECT:     LiberNT
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the PowerShell signature provider
# COPYRIGHT:   Copyright 2026 LiberNT

spec2def(pwrshsip.dll pwrshsip.spec)

list(APPEND SOURCE
    pwrshsip.c
    ${CMAKE_CURRENT_BINARY_DIR}/pwrshsip.def)

add_library(pwrshsip MODULE ${SOURCE} pwrshsip.rc)
set_module_type(pwrshsip win32dll UNICODE)
add_importlibs(pwrshsip crypt32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET pwrshsip DESTINATION reactos/system32 FOR all)
